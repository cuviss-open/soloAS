#include "AngelscriptDebugServer.h"
                                                                                                       
#include "SocketSubsystem.h"
                                                                                                     
                                                                                                   
#include "SoloASEngineCompat.h"
                                                                                                 
#include "AngelscriptManager.h"
#include "AngelscriptDocs.h"
                                                                                                   
#include "AngelscriptCoreExtensionPoints.h"
                                                                                                 
                                                                                              
#include "HAL/FileManager.h"
                                                                                            

#include "AngelscriptCodeModule.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h" 

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetData.h"
#include "AngelscriptSettings.h"
#include "ClassGenerator/ASClass.h"

#include "Blueprint/BlueprintSupport.h"
#include "Misc/PackageName.h"
#include "Misc/MessageDialog.h"
                                                                                                                        
#include "Misc/Paths.h"
                                                                                                                      

#include "StartAngelscriptHeaders.h"
#include "AngelscriptInclude.h"
#include "as_scriptfunction.h"
#include "as_objecttype.h"
#include "as_module.h"
#include "as_context.h"
#include "as_scriptengine.h"
#include "EndAngelscriptHeaders.h"

#if WITH_EDITOR
#include "SourceCodeNavigation.h"
#include "Editor.h"

const FName NAME_ScriptKeywords("ScriptKeywords");
const TArray<FName> NAMES_InformedMeta = {
	"DelegateBindType",
	"DelegateFunctionParam",
	"DelegateObjectParam",
	"DelegateWildcardParam",
};
#endif

#if PLATFORM_WINDOWS && WITH_AS_DEBUGSERVER
THIRD_PARTY_INCLUDES_START
#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/MinWindows.h"
#include <DbgHelp.h>
#include "Windows/HideWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_END
#endif

int AngelscriptDebugServer::DebugAdapterVersion = 0;

namespace DataBreakpoint_Windows
{
#if PLATFORM_WINDOWS && WITH_AS_DEBUGSERVER

	static PVOID DegbugRegisterExceptionHandlerHandle;
	static bool GClearDataBreakpoints = false;

	struct FThreadContextGuard
	{
		HANDLE Thread;
		FThreadContextGuard(HANDLE InThread)
		{
			Thread = InThread;
			SuspendThread(Thread);
		}

		~FThreadContextGuard()
		{
			ResumeThread(Thread);
		}
	};

	void ApplyBreakpointsToThreadContext(const TArray<FAngelscriptDataBreakpoint>& Breakpoints, CONTEXT& Context)
	{
		// Disable all registers initially
		Context.Dr7 &= 0xFFFFFFFFFFFFFF00;

		TArray<uint8> ModifiedRegisters;
		for (uint8 RegisterToModify = 0; RegisterToModify < Breakpoints.Num(); RegisterToModify++)
		{
			if (Breakpoints[RegisterToModify].Status != EAngelscriptDataBreakpointStatus::Keep)
			{
				continue;
			}

			switch (RegisterToModify)
			{
			case 0: Context.Dr0 = Breakpoints[RegisterToModify].Address; break;
			case 1: Context.Dr1 = Breakpoints[RegisterToModify].Address; break;
			case 2: Context.Dr2 = Breakpoints[RegisterToModify].Address; break;
			case 3: Context.Dr3 = Breakpoints[RegisterToModify].Address; break;
			}

			Context.Dr7 |= static_cast<DWORD64>(0x1) << (RegisterToModify * 2); // Local enable
			// For now we dont need global breakpoints
			//Context.Dr7 |= static_cast<DWORD64>(0x1) << (RegisterToUse * 2 + 1); // Global enable

			DWORD64 BreakpointSettings = 0x1; // Writes only
			switch (Breakpoints[RegisterToModify].AddressSize)
			{
			case 1: break;
			case 2: BreakpointSettings |= 0b0100; break;
			case 4: BreakpointSettings |= 0b1100; break;
			case 8: BreakpointSettings |= 0b1000; break;
			}

			Context.Dr7 |= static_cast<DWORD64>(BreakpointSettings) << (16 + RegisterToModify * 4);
		}
	}

	static HANDLE GetThreadAgnosticCurrentThreadHandle()
	{
		// GetCurrentThread() returns a psuedo-handle that refers to the current thread wherever it is used, so we need a "real" 
		// handle that actually refers to the current thread, even if used from another thread.
		HANDLE RealHandle;
		DuplicateHandle(GetCurrentProcess(),
			GetCurrentThread(),
			GetCurrentProcess(),
			&RealHandle,
			0,
			1,
			DUPLICATE_SAME_ACCESS);
		return RealHandle;
	}

	struct FUpdateDebugRegisterThread : FRunnable
	{
		explicit FUpdateDebugRegisterThread(HANDLE InThreadToDebug, const TArray<FAngelscriptDataBreakpoint>& InBreakpoints)
			: ThreadToDebug(InThreadToDebug), Breakpoints(InBreakpoints)
		{
			ThreadToDebug = InThreadToDebug;
			Thread.Reset(FRunnableThread::Create(this, TEXT("Angelscript Update Debug Register Thread"), 0, TPri_Highest));
		}
		~FUpdateDebugRegisterThread()
		{
			Thread->WaitForCompletion();
		}

		virtual uint32 Run() override
		{
			CONTEXT Context;
			memset(&Context, 0, sizeof(Context));
			FThreadContextGuard ContextGuard(ThreadToDebug);

			// Doesn't seem like the data returned here is the same as the one we set, which I find somewhat strange. But we overwrite it anyways here..
			if (!GetThreadContext(ThreadToDebug, &Context))
			{
				UE_LOG(Angelscript, Error, TEXT("FUpdateDebugRegisterThread: Failed to get ThreadContext!"));
				return INDEX_NONE;
			}

			Context.ContextFlags = CONTEXT_DEBUG_REGISTERS;
			// Initialize Dr7 according to https://en.wikipedia.org/wiki/X86_debug_register
			// I.e Bit 10 should be 1, Bit 14,15 and 32-63 should be 0, everything else are values we set, so we zero them as well
			Context.Dr7 &= 0x0000000000003F00;
			Context.Dr7 |= 0x001000000000;

			ApplyBreakpointsToThreadContext(Breakpoints, Context);

			// TODO: can we use __readdr and __writedr on the game thread instead?, without suspending?

			if (!SetThreadContext(ThreadToDebug, &Context))
			{
				UE_LOG(Angelscript, Error, TEXT("FUpdateDebugRegisterThread: Failed to set ThreadContext!"));
				return INDEX_NONE;
			}

			return 0;
		}

	private:
		HANDLE ThreadToDebug;
		TArray<FAngelscriptDataBreakpoint> Breakpoints;
		TUniquePtr<FRunnableThread> Thread;
	};

	LONG WINAPI DebugRegisterExceptionHandler(EXCEPTION_POINTERS* ExceptionInfo)
	{
		// Good to know things about the context of this function call
		// * Uses same stack as calling context
		// * Don't do any form of heap allocation, as if the function is called from a malloc
		// context we might "steal" memory they were about to use, resulting in a crash after returning program flow.

		// TODO: This function should probably guard a bit better against multithreading, if we get exceptions from multiple threads
		if (ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_SINGLE_STEP && (ExceptionInfo->ContextRecord->Dr6 & 0xF) > 0)
		{
			auto DebugServer = FAngelscriptManager::Get().DebugServer;

			bool bCppBreakpointTriggered = false;
			bool bBreakpointTriggered = false;
			for (uint8 i = 0; i < FAngelscriptDebugServer::DATA_BREAKPOINT_HARDWARE_LIMIT; i++)
			{
				if ((ExceptionInfo->ContextRecord->Dr6 & (static_cast<DWORD64>(0x1) << i)) == 0)
				{
					continue;
				}

				if (!DebugServer->DataBreakpoints.IsValidIndex(i))
				{
					continue;
				}

				auto& Breakpoint = DebugServer->DataBreakpoints[i];
				if (Breakpoint.Status != EAngelscriptDataBreakpointStatus::Keep)
				{
					continue;
				}

				if (Breakpoint.HitCount > 0)
				{
					Breakpoint.HitCount--;

					// Breakpoints with a HitCount only trigger once they reach 0 hits left
					if (Breakpoint.HitCount == 0)
					{
						Breakpoint.Status = EAngelscriptDataBreakpointStatus::Remove_ReachedHitCount;
						Breakpoint.bTriggered = true;
					}
				}
				else
				{
					Breakpoint.bTriggered = true;
				}

				asCContext* Context = (asCContext*)asGetActiveContext();
				Breakpoint.Context = Context;
				bCppBreakpointTriggered |= (Breakpoint.bTriggered && Breakpoint.bCppBreakpoint);
				bBreakpointTriggered |= Breakpoint.bTriggered;
			}

			// AS breakpoints are deferred to the next script line (hence why we cache line number here), since we need to use heap memory to properly handle it
			if (bBreakpointTriggered)
			{
				DebugServer->bBreakNextScriptLine = true;

				ApplyBreakpointsToThreadContext(DebugServer->DataBreakpoints, *ExceptionInfo->ContextRecord);
			}

			// Still unsure how the RF (Resume Flags) of the EFlags register works, I'm guessing it is handled by VS, or 
			// automatically handled by the hardware (but I see posts that mention you should set it to avoid an infinite breakpoint
			// loop, but I've yet to see that)

			// Zero out breakpoint detection flags, if not we will get multiple triggers for each interrupt
			ExceptionInfo->ContextRecord->Dr6 &= (~static_cast<DWORD>(0)) & 0x0;
			ExceptionInfo->ContextRecord->ContextFlags |= CONTEXT_DEBUG_REGISTERS;

			if (bCppBreakpointTriggered && FPlatformMisc::IsDebuggerPresent())
			{
				UE_DEBUG_BREAK();
			}

			// Call ClearAllAngelscriptDataBreakpointsFromHandler() from the debugger immediate window to exit a spamming data breakpoint
			if (GClearDataBreakpoints)
			{
				for (int i = 0; i < DebugServer->DataBreakpoints.Num(); i++)
				{
					DebugServer->DataBreakpoints[i].bTriggered = false;
					DebugServer->DataBreakpoints[i].Status = EAngelscriptDataBreakpointStatus::Remove_ReachedHitCount;
				}

				GClearDataBreakpoints = false;
				DebugServer->bBreakNextScriptLine = false;
			}
			else if (bBreakpointTriggered)
			{
				DebugServer->bBreakNextScriptLine = true;
			}

			FAngelscriptManager::Get().UpdateLineCallbackState();

			// Prevent the exception from propagating further
			return EXCEPTION_CONTINUE_EXECUTION;
		}

		// Let the OS deal with the exception as normal
		return EXCEPTION_CONTINUE_SEARCH;
	}
#endif
}

void ClearAllAngelscriptDataBreakpointsFromHandler()
{
#if PLATFORM_WINDOWS && WITH_AS_DEBUGSERVER
	DataBreakpoint_Windows::GClearDataBreakpoints = true;
#endif
}

                                                                                                       
bool FAngelscriptDebugServer::HasClientEndpoint(const FString& Endpoint) const
{
	auto* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!Sockets) return false;
	for (FSocket* Client : Clients)
	{
		TSharedRef<FInternetAddr> Peer = Sockets->CreateInternetAddr();
		if (Client && Client->GetConnectionState() == SCS_Connected && Client->GetPeerAddress(*Peer)
			&& Peer->ToString(true) == Endpoint) return true;
	}
	return false;
}
                                                                                                     
bool FAngelscriptDebugServer::HandleConnectionAccepted(class FSocket* ClientSocket, const FIPv4Endpoint& ClientEndpoint)
{
	UE_LOG(Angelscript, Log, TEXT("Received angelscript debug connection from %s"), *ClientEndpoint.ToText().ToString());
	PendingClients.Enqueue(ClientSocket);
	return true;
}

FAngelscriptDebugServer::FAngelscriptDebugServer(int Port)
{
                                                                                              
    {
        auto& Access = AngelscriptCoreExtensionPoints::Private::DebugAccess();
        FScopeLock Lock(&Access.Mutex);
        ++Access.Servers;
    }
                                                                                            
	Listener = new FTcpListener(FIPv4Endpoint(FIPv4Address::Any, Port));
	Listener->OnConnectionAccepted().BindRaw(this, &FAngelscriptDebugServer::HandleConnectionAccepted);

	UE_LOG(Angelscript, Log, TEXT("Angelscript debug server listening on %s"), *Listener->GetLocalEndpoint().ToText().ToString());
#if PLATFORM_WINDOWS && WITH_AS_DEBUGSERVER
	if (DataBreakpoint_Windows::DegbugRegisterExceptionHandlerHandle)
	{
		::RemoveVectoredExceptionHandler(DataBreakpoint_Windows::DegbugRegisterExceptionHandlerHandle);
	}
	DataBreakpoint_Windows::DegbugRegisterExceptionHandlerHandle = ::AddVectoredExceptionHandler(0, DataBreakpoint_Windows::DebugRegisterExceptionHandler);
#endif
}

                                                                                              
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
FAngelscriptDebugServer::FAngelscriptDebugServer(FTestWithoutListener)
    : Listener(nullptr)
{
    auto& Access = AngelscriptCoreExtensionPoints::Private::DebugAccess();
    FScopeLock Lock(&Access.Mutex);
    ++Access.Servers;
}
#endif
                                                                                            

FAngelscriptDebugServer::~FAngelscriptDebugServer()
{
                                                                                              
    if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
        DrainDebugAccess();
    {
        auto& Access = AngelscriptCoreExtensionPoints::Private::DebugAccess();
        FScopeLock Lock(&Access.Mutex);
        --Access.Servers;
    }
                                                                                            
                                                                                              
#if PLATFORM_WINDOWS && WITH_AS_DEBUGSERVER
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
	if (Listener)
#endif
	{
		::RemoveVectoredExceptionHandler(DataBreakpoint_Windows::DegbugRegisterExceptionHandlerHandle);
		DataBreakpoint_Windows::DegbugRegisterExceptionHandlerHandle = nullptr;
	}
#endif
                                                                                            

	if (Listener)
	{
		Listener->Stop();
		delete Listener;
		Listener = NULL;
	}
}

void FAngelscriptDebugServer::Tick()
{
	ProcessMessages();
}

void FAngelscriptDebugServer::ProcessException(class asIScriptContext* Context)
{
                                                                                              
    TGuardValue<asIScriptFunction*> ExceptionScope(DebugStopFunction,
        AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire)
            && Context ? Context->GetExceptionFunction() : nullptr);
                                                                                            
	if (bIsPaused)
	{
		// Maybe we need to do something if an exception occurs while paused?
		return;
	}

	ProcessMessages();

	if (!bIsDebugging)
	{
		return;
	}

                                                                                              
    if (!HasDebugStopReaders(Context ? Context->GetFunction(0) : nullptr)) return;
                                                                                            
	FStoppedMessage StopMsg;
	StopMsg.Reason = TEXT("exception");

	const ANSICHAR* ExceptionString = Context->GetExceptionString();
	if (ExceptionString)
		StopMsg.Text = ANSI_TO_TCHAR(ExceptionString);

	PauseExecution(&StopMsg);
}

void FAngelscriptDebugServer::ProcessScriptLine(class asCContext* Context)
{
	// Early out from the line callback if we're not debugging
	if (!bIsDebugging)
		return;


	// Don't run the line callback if we're already in a breakpoint
	if (bIsPaused)
		return;

	// Don't break if we're stopping the engine
	if (IsEngineExitRequested())
		return;
                                                                                              
    if (!HasDebugStopReaders(Context ? Context->GetFunction(0) : nullptr)) return;
                                                                                            


	if (DataBreakpoints.Num() > 0 && bBreakNextScriptLine)
	{
		FAngelscriptClearDataBreakpoints ClearMessage;
		TArray<FString> TriggeredBreakpoints;

		for (int i = DataBreakpoints.Num() - 1; i >= 0; i--)
		{
			auto& Breakpoint = DataBreakpoints[i];

			if (Breakpoint.bTriggered)
			{
				if (bBreakNextScriptLine)
				{
					bBreakNextScriptLine = false;
					FAngelscriptManager::Get().UpdateLineCallbackState();
				}

				FString InfoText = "";
				switch (Breakpoint.Status)
				{
					case EAngelscriptDataBreakpointStatus::Keep:
					{
						InfoText = Breakpoint.Context == nullptr ?
							FString::Printf(TEXT("Data breakpoint (%s) triggered in C++!"), *Breakpoint.Name) :
							FString::Printf(TEXT("Data breakpoint (%s) triggered!"), *Breakpoint.Name);
					}
					break;
					case EAngelscriptDataBreakpointStatus::Remove_OutOfScope:
					{
						InfoText = FString::Printf(TEXT("Variable Out Of Scope (%s), Data Breakpoint disabled!"), *Breakpoint.Name);
					}
					break;
					case EAngelscriptDataBreakpointStatus::Remove_ReachedHitCount:
					{
						InfoText = Breakpoint.Context == nullptr ?
							FString::Printf(TEXT("Data breakpoint (%s) triggered in C++! (HitCount reached, Data Breakpoint disabled!)"), *Breakpoint.Name) :
							FString::Printf(TEXT("Data breakpoint (%s) triggered! (HitCount reached, Data Breakpoint disabled!)"), *Breakpoint.Name);
					}
					break;
				}

				TriggeredBreakpoints.Add(InfoText);
				Breakpoint.bTriggered = false;
			}

			if (Breakpoint.Status != EAngelscriptDataBreakpointStatus::Keep)
			{
				ClearMessage.Ids.Add(Breakpoint.Id);
				DataBreakpoints.RemoveAtSwap(i);
			}
		}

		for (const FString& InfoText : TriggeredBreakpoints)
		{
			FStoppedMessage Msg;
			Msg.Text = InfoText;
			Msg.Reason = TEXT("exception");
			PauseExecution(&Msg);
		}

		if (ClearMessage.Ids.Num() > 0)
		{
			SendMessageToAll(EDebugMessageType::ClearDataBreakpoints, ClearMessage);
			UpdateDataBreakpoints();
		}
	}

	bool bWasStep = false;
	bool bWasIgnored = false;
	if (bBreakNextScriptLine)
	{
		bool bShouldBreak = true;

		if (ConditionBreakFrame != -1 && ConditionBreakFunction != nullptr)
		{
			int32 CallstackSize = Context->GetCallstackSize();
			int32 CheckFrame = CallstackSize - ConditionBreakFrame - 1;
			if (CheckFrame > 0 && Context->GetFunction(CheckFrame) == ConditionBreakFunction)
			{
				bShouldBreak = false;
			}
		}

		// Never step into automatically generated code, since we have nowhere to place the cursor
		if (auto* Function = (asCScriptFunction*)Context->GetFunction(0))
		{
                                                                                                     
			if (Function->traits.GetTrait(asTRAIT_GENERATED_FUNCTION) && !Function->userMappedGeneratedFunction)
                                                                                                   
			{
				bShouldBreak = false;
			}
		}

		if (bShouldBreak)
		{
			bWasStep = true;
			bIsPaused = true;
			bBreakNextScriptLine = false;

			ConditionBreakFrame = -1;
			ConditionBreakFunction = nullptr;

			FAngelscriptManager::Get().UpdateLineCallbackState();
		}
	}
	else if (BreakpointCount > 0
		&& Context->m_currentFunction != nullptr
		&& Context->m_currentFunction->module != nullptr
		&& Context->m_currentFunction->module->hasBreakPoints)
	{
		const char* Section = nullptr;
		int32 Line = Context->GetLineNumber(0, nullptr, &Section);

		if (Section != nullptr)
		{
                                                                                                     
			if (Line == IgnoreBreakLine && Section == IgnoreBreakSection
				&& (!Context->m_currentFunction->userMappedGeneratedFunction || Context->m_currentFunction == IgnoreBreakFunction))
                                                                                                   
				bWasIgnored = true;

			TSharedPtr<FFileBreakpoints>& ActiveBreakpoints = SectionBreakpoints.FindOrAdd(Section);
			if (!ActiveBreakpoints.IsValid())
			{
				TSharedPtr<FFileBreakpoints>& BreakpointStore = Breakpoints.FindOrAdd(ANSI_TO_TCHAR(Context->m_currentFunction->module->GetBaseModuleName().AddressOf()));
				if (!BreakpointStore.IsValid())
				{
					BreakpointStore = MakeShared<FFileBreakpoints>();
				}

				ActiveBreakpoints = BreakpointStore;
			}

			if (ActiveBreakpoints->Lines.Contains(Line) && !bWasIgnored)
			{
				if (ShouldBreakOnActiveSide())
				{
					bIsPaused = true;
					IgnoreBreakLine = Line;
					IgnoreBreakSection = Section;
                                                                                                     
					IgnoreBreakFunction = Context->m_currentFunction;
					bIgnoreBreakMappedModule = Context->m_currentFunction->module->hasUserMappedGeneratedFunctions;
                                                                                                   
				}
			}
		}
	}

	if (!bWasIgnored && !bIsPaused)
	{
                                                                                                     
		const auto* CurrentFunction = Context->m_currentFunction;
		bool bNestedWhileIgnored = false;
		if (IgnoreBreakFunction && bIgnoreBreakMappedModule && CurrentFunction != IgnoreBreakFunction)
		{
			for (asUINT Frame = 1; Frame < Context->GetCallstackSize(); ++Frame)
			{
				if (Context->GetFunction(Frame) == IgnoreBreakFunction) { bNestedWhileIgnored = true; break; }
			}
		}
		if (!bNestedWhileIgnored)
		{
                                                                                                   
		IgnoreBreakLine = -1;
		IgnoreBreakSection = nullptr;
                                                                                                     
		IgnoreBreakFunction = nullptr;
		bIgnoreBreakMappedModule = false;
		}
                                                                                                   
	}

	if (bIsPaused)
	{
		FStoppedMessage StopMsg;
		StopMsg.Reason = bWasStep ? TEXT("step") : TEXT("breakpoint");

		PauseExecution(&StopMsg);
	}
}

void FAngelscriptDebugServer::ProcessScriptStackPop(class asCContext* Context, void* OldStackFrameStart, void* OldStackFrameEnd)
{
	for (auto& Breakpoint : DataBreakpoints)
	{
		void* BreakpointAddress = reinterpret_cast<void*>(Breakpoint.Address);
		// Stack grows downwards, so start is a higher address and end is a lower address
		if (BreakpointAddress <= OldStackFrameStart && BreakpointAddress >= OldStackFrameEnd)
		{
			Breakpoint.Status = EAngelscriptDataBreakpointStatus::Remove_OutOfScope;
			Breakpoint.bTriggered = true;
			Breakpoint.Context = Context;

			bBreakNextScriptLine = true;
			FAngelscriptManager::Get().UpdateLineCallbackState();
		}
	}
}

bool FAngelscriptDebugServer::ShouldBreakOnActiveSide()
{
	UObject* WorldContext = FAngelscriptManager::CurrentWorldContext;
	if (WorldContext == nullptr)
		return true;

	auto& Delegate = FAngelscriptCodeModule::GetDebugCheckBreakOptions();
	if (Delegate.IsBound())
	{
                                                                                              
        if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
        {
            bool bAllowed = false;
            for (const auto& Client : DebugSessions)
                if (DebugPauseSessions.Contains(Client.Value) && AngelscriptCoreExtensionPoints::Private::DebugAccess().Allow(
                    DebugView(Client.Key, EDebugMessageType::BreakOptions, AngelscriptCoreExtensionPoints::EDebugAccessPhase::Read)))
                    { bAllowed = true; break; }
            if (!bAllowed) return false;
        }
                                                                                            
		return Delegate.Execute(BreakOptions, WorldContext);
	}

	return true;
}

void FAngelscriptDebugServer::PauseExecution(FStoppedMessage* StopMessage)
{
                                                                                              
    auto* StopContext = asGetActiveContext();
    if (!HasDebugStopReaders(StopContext ? StopContext->GetFunction(0) : nullptr)) return;
                                                                                            

	bIsPaused = true;

	if (StopMessage != nullptr)
	{
		SendMessageToAll(EDebugMessageType::HasStopped, *StopMessage);
	}
	else
	{
		FStoppedMessage StopMsg;
		StopMsg.Reason = TEXT("pause");

		SendMessageToAll(EDebugMessageType::HasStopped, StopMsg);
	}

	// Reset loop detection on context so we don't trigger timeouts during breakpoints
	auto* Context = (asCContext*)asGetActiveContext();
	Context->m_loopDetectionTimer = -1.0;

	// Wait for the debugger to unpause
	while (bIsPaused)
	{
		ProcessMessages();
		FPlatformProcess::Sleep(0);
	}

                                                                                              
    DebugFrames.Empty();
                                                                                            
	FEmptyMessage ContinueMsg;
	SendMessageToAll(EDebugMessageType::HasContinued, ContinueMsg);

}

void FAngelscriptDebugServer::SleepForCommunicate(float Duration)
{
	double UnSleepTime = FPlatformTime::Seconds() + Duration;
	while (FPlatformTime::Seconds() < UnSleepTime)
	{
		ProcessMessages();
		FPlatformProcess::Sleep(0);
	}
}


void FAngelscriptDebugServer::ProcessMessages()
{
                                                                                              
    if (bDrainingDebugAccess) return;
    if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire) && !IsInGameThread()) return;
                                                                                            
	if (!PendingClients.IsEmpty())
	{
		FSocket* Client = NULL;
		while (PendingClients.Dequeue(Client))
		{
			UE_LOG(Angelscript, Log, TEXT("Added angelscript debug client from %s"), *Client->GetDescription());
			Clients.Add(Client);
                                                                                              
            if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
            {
                static uint64 NextSession = 0;
                DebugSessions.Add(Client, ++NextSession);
            }
                                                                                            

		}
	}

	for (int32 ClientIndex = Clients.Num() - 1; ClientIndex >= 0; --ClientIndex)
	{
		TArray<FQueuedMessage>& Queue = QueuedSends.FindOrAdd(Clients[ClientIndex]);
		if (Clients[ClientIndex]->GetConnectionState() != SCS_Connected
			|| (Queue.Num() > 0 && Queue[0].FirstTry >= 0.0 && Queue[0].FirstTry < FPlatformTime::Seconds() - 10.0))
		{
			UE_LOG(Angelscript, Log, TEXT("Removing angelscript debug client from %s"), *Clients[ClientIndex]->GetDescription());
			Clients[ClientIndex]->Close();

			if (ClientsThatAreDebugging.Contains(Clients[ClientIndex]))
			{
				ClientsThatAreDebugging.RemoveSwap(Clients[ClientIndex]);
				if (ClientsThatAreDebugging.Num() == 0)
				{
					bIsDebugging = false;
					bIsPaused = false;
					ClearAllBreakpoints();
					FAngelscriptManager::Get().UpdateLineCallbackState();
				}
			}

			ClientsThatWantDebugDatabase.RemoveSwap(Clients[ClientIndex]);
                                                                                              
            ClearDebugSessionBreakpoints(Clients[ClientIndex]);
            if (uint64* Session = DebugSessions.Find(Clients[ClientIndex]))
            {
                DebugFrames.Remove(*Session);
                DebugPauseSessions.Remove(*Session);
                if (DebugPauseSessions.IsEmpty()) { bIsPaused = false; DebugFrames.Empty(); }
                DebugSessions.Remove(Clients[ClientIndex]);
                DebugInputs.Remove(Clients[ClientIndex]);
            }
                                                                                            
			QueuedSends.Remove(Clients[ClientIndex]);
			Clients.RemoveAtSwap(ClientIndex);
		}
	}

	for (TArray<class FSocket*>::TIterator ClientIt(Clients); ClientIt; ++ClientIt)
	{
		FSocket* Client = *ClientIt;
                                                                                              
        if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
        {
            if (ProcessDebugInput(Client)) TrySendingMessages(Client);
            continue;
        }
                                                                                            
		uint32 DataSize = 0;

		while (Client->HasPendingData(DataSize))
		{
			int32 BytesReceived = 0;
			int32 PacketSize = -1;

			FArrayReaderPtr Datagram = MakeShareable(new FArrayReader(true));
			Datagram->SetNumUninitialized(sizeof(PacketSize));

			// Loop to get packet size
			if (BytesReceived < sizeof(PacketSize))
			{
				while (BytesReceived < sizeof(PacketSize))
				{
					int32 BytesRead = 0;
					Client->Recv(Datagram->GetData(), Datagram->Num() - BytesReceived, BytesRead);
					BytesReceived += BytesRead;
				}

				*Datagram << PacketSize;
			}

			if (PacketSize <= 0 || PacketSize > 1024 * 1024)
				break;

			// Loop until all data received
			BytesReceived = 0;
			Datagram = MakeShareable(new FArrayReader(true));
			Datagram->SetNumUninitialized(PacketSize);
			while (BytesReceived < PacketSize)
			{
				int32 BytesRead = 0;
				Client->Recv(Datagram->GetData(), Datagram->Num() - BytesReceived, BytesRead);
				BytesReceived += BytesRead;
			}

			EDebugMessageType MessageType;
			*Datagram << MessageType;

			HandleMessage(MessageType, Datagram, Client);
		}

		TrySendingMessages(Client);
	}

	// Send pings to actively debugging clients every once in a while to detect disconnections
	if (bIsDebugging && FPlatformTime::Seconds() >= NextPingDebuggerAliveTime)
	{
		for (auto* Client : ClientsThatAreDebugging)
		{
			FEmptyMessage EmptyMessage;
			SendMessageToClient(Client, EDebugMessageType::PingAlive, EmptyMessage);
		}

		NextPingDebuggerAliveTime = FPlatformTime::Seconds() + 5.0;
	}

	if (bIsPaused && CallstackRequests.Num() > 0)
	{
		for(auto* Socket : CallstackRequests)
			SendCallStack(Socket);
		CallstackRequests.Empty();
	}
}

                                                                                              
static TSharedPtr<FAngelscriptModuleDesc> ResolveDebugBreakpointModule(FAngelscriptManager& Manager,
    const FString& Filename, TSharedPtr<FAngelscriptModuleDesc> Hint)
{
    // Appended modules need not follow Runtime's root-relative names. The filename
    // carried by the client is authoritative for gated source operations.
    const auto HasSection = [&Filename](const FAngelscriptModuleDesc& Module)
    {
        return Module.Code.ContainsByPredicate([&Filename](const FAngelscriptModuleDesc::FCodeSection& Section)
        {
            return FPaths::IsSamePath(Filename, Section.AbsoluteFilename);
        });
    };
    if (Hint.IsValid() && HasSection(*Hint)) return Hint;
    TSharedPtr<FAngelscriptModuleDesc> Found;
    for (const auto& Module : Manager.GetActiveModules())
    {
        if (!Module->ScriptModule || !HasSection(*Module)) continue;
        if (Found.IsValid()) return nullptr;
        Found = Module;
    }
    return Found;
}
                                                                                            

void FAngelscriptDebugServer::HandleMessage(EDebugMessageType MessageType, FArrayReaderPtr Datagram, class FSocket* Client)
{
                                                                                              
    using namespace AngelscriptCoreExtensionPoints;
    Private::FDebugReadScope AccessRead(DebugView(Client, MessageType, EDebugAccessPhase::Control));
    if (Private::DebugAccess().Enabled.load(std::memory_order_acquire))
    {
        if (!IsInGameThread() || bDrainingDebugAccess || !AccessRead.View.SessionId) return;
        switch (MessageType)
        {
        case EDebugMessageType::RequestVariables:
        case EDebugMessageType::RequestEvaluate:
        case EDebugMessageType::SetBreakpoint:
        case EDebugMessageType::ClearBreakpoints:
            break;
        case EDebugMessageType::Disconnect:
        case EDebugMessageType::StopDebugging:
            if (!ClientsThatAreDebugging.Contains(Client)) return;
            break;
        case EDebugMessageType::Continue:
            if (!(bIsPaused && DebugPauseSessions.Contains(AccessRead.View.SessionId))
                && !Private::AllowDebugRead(AccessRead.View)) return;
            break;
        case EDebugMessageType::SetDataBreakpoints:
        case EDebugMessageType::ClearDataBreakpoints:
            return;
        case EDebugMessageType::RequestDebugDatabase:
        case EDebugMessageType::StartDebugging:
        case EDebugMessageType::Pause:
        case EDebugMessageType::StepIn:
        case EDebugMessageType::StepOut:
        case EDebugMessageType::StepOver:
        case EDebugMessageType::EngineBreak:
        case EDebugMessageType::RequestCallStack:
        case EDebugMessageType::GoToDefinition:
        case EDebugMessageType::BreakOptions:
        case EDebugMessageType::RequestBreakFilters:
        case EDebugMessageType::StopPIE:
        case EDebugMessageType::FindAssets:
        case EDebugMessageType::CreateBlueprint:
            if (!Private::AllowDebugRead(AccessRead.View)) return;
            break;
        default:
            return;
        }
        if (MessageType == EDebugMessageType::Continue || MessageType == EDebugMessageType::StepIn
            || MessageType == EDebugMessageType::StepOut || MessageType == EDebugMessageType::StepOver
            || MessageType == EDebugMessageType::StopDebugging)
            DebugFrames.Empty();
    }
                                                                                            
	if (MessageType == EDebugMessageType::RequestDebugDatabase)
	{
		ClientsThatWantDebugDatabase.Add(Client);
		SendDebugDatabase(Client);
		FAngelscriptManager::Get().EmitDiagnostics(Client);
	}
	else if (MessageType == EDebugMessageType::Pause)
	{
		bBreakNextScriptLine = true;

		ConditionBreakFrame = -1;
		ConditionBreakFunction = nullptr;

		FAngelscriptManager::Get().UpdateLineCallbackState();
	}
	else if (MessageType == EDebugMessageType::Continue)
	{
		bIsPaused = false;
		bBreakNextScriptLine = false;

		ConditionBreakFrame = -1;
		ConditionBreakFunction = nullptr;

		FAngelscriptManager::Get().UpdateLineCallbackState();
	}
	else if (MessageType == EDebugMessageType::StepIn)
	{
		bBreakNextScriptLine = true;
		bIsPaused = false;

		ConditionBreakFrame = -1;
		ConditionBreakFunction = nullptr;

		FAngelscriptManager::Get().UpdateLineCallbackState();
	}
	else if (MessageType == EDebugMessageType::StepOver)
	{
		bBreakNextScriptLine = true;
		bIsPaused = false;

		auto* Context = asGetActiveContext();
		if (Context)
		{
			int32 CallstackSize = Context->GetCallstackSize();
			ConditionBreakFrame = CallstackSize - 1;
			ConditionBreakFunction = Context->GetFunction(0);
		}
		else
		{
			ConditionBreakFrame = -1;
			ConditionBreakFunction = nullptr;
		}

		FAngelscriptManager::Get().UpdateLineCallbackState();
	}
	else if (MessageType == EDebugMessageType::StepOut)
	{
		bBreakNextScriptLine = true;
		bIsPaused = false;

		auto* Context = asGetActiveContext();
		if (Context && Context->GetCallstackSize() >= 2)
		{
			int32 CallstackSize = Context->GetCallstackSize();
			ConditionBreakFrame = CallstackSize - 2;
			ConditionBreakFunction = Context->GetFunction(1);
		}
		else
		{
			ConditionBreakFrame = -1;
			ConditionBreakFunction = nullptr;
		}

		FAngelscriptManager::Get().UpdateLineCallbackState();
	}
	else if (MessageType == EDebugMessageType::StartDebugging)
	{
		FStartDebuggingMessage Msg;
		*Datagram << Msg;
		
		bIsDebugging = true;
		AngelscriptDebugServer::DebugAdapterVersion = Msg.DebugAdapterVersion;

		FDebugServerVersionMessage DebugServerVersionMessage;
		DebugServerVersionMessage.DebugServerVersion = DEBUG_SERVER_VERSION;
		SendMessageToClient(Client, EDebugMessageType::DebugServerVersion, DebugServerVersionMessage);
		
		BreakOptions.Empty();
                                                                                              
        if (Private::CurrentDebugRead()) ClearDebugSessionBreakpoints(Client);
        else
                                                                                            
		ClearAllBreakpoints();

		ClientsThatAreDebugging.Add(Client);
		FAngelscriptManager::Get().UpdateLineCallbackState();
	}
	else if (MessageType == EDebugMessageType::StopDebugging)
	{
		bIsDebugging = false;
                                                                                              
        if (!Private::CurrentDebugRead() || DebugPauseSessions.Contains(AccessRead.View.SessionId))
                                                                                            
		bIsPaused = false;
                                                                                              
        if (Private::CurrentDebugRead()) ClearDebugSessionBreakpoints(Client);
        else
                                                                                            
		ClearAllBreakpoints();

		ClientsThatAreDebugging.Remove(Client);
                                                                                              
        if (Private::CurrentDebugRead()) bIsDebugging = !ClientsThatAreDebugging.IsEmpty();
                                                                                            

		FAngelscriptManager::Get().UpdateLineCallbackState();
	}
	else if (MessageType == EDebugMessageType::RequestCallStack)
	{
		CallstackRequests.Add(Client);
	}
	else if (MessageType == EDebugMessageType::ClearBreakpoints)
	{
		FAngelscriptClearBreakpoints BP;
		*Datagram << BP;

		BP.Filename = CanonizeFilename(BP.Filename);
		
		auto& Manager = FAngelscriptManager::Get();
		auto ModuleDesc = Manager.GetModuleByFilenameOrModuleName(BP.Filename, BP.ModuleName);
                                                                                              
        if (Private::DebugAccess().Enabled.load(std::memory_order_acquire))
        {
            ModuleDesc = ResolveDebugBreakpointModule(Manager, BP.Filename, MoveTemp(ModuleDesc));
            if (!ModuleDesc.IsValid() || !ModuleDesc->ScriptModule) return;
            auto View = AccessRead.View;
            View.Scope = EDebugAccessScope::Script;
            View.ModuleGenerationId = { ModuleDesc->ModuleName,
                Private::GetModuleGeneration(static_cast<asCModule*>(ModuleDesc->ScriptModule)) };
            View.SourceIdentity.Reset();
            for (const auto& Section : ModuleDesc->Code)
                if (FPaths::IsSamePath(BP.Filename, Section.AbsoluteFilename))
                    { View.SourceIdentity = Section.AbsoluteFilename; break; }
            if (!Private::AllowDebugRead(View) || !Private::AllowDebugModule(ModuleDesc->ScriptModule)) return;
            AccessRead.View = View;
        }
                                                                                            


		const FString& Key = ModuleDesc.IsValid() ? ModuleDesc->ModuleName : BP.Filename;
                                                                                              
        if (Private::CurrentDebugRead()) { ClearDebugSessionBreakpoints(Client, &Key); return; }
                                                                                            
		TSharedPtr<FFileBreakpoints>& Active = Breakpoints.FindOrAdd(Key);
		if (!Active.IsValid())
		{
			Active = MakeShared<FFileBreakpoints>();
		}

		BreakpointCount -= Active->Lines.Num();
		Active->Lines.Empty();

		if (Active->Module.IsValid())
		{
			auto* Module = (asCModule*)Active->Module->ScriptModule;
			if (Module != nullptr)
				Module->hasBreakPoints = false;
		}
	}
	else if (MessageType == EDebugMessageType::SetBreakpoint)
	{
		FAngelscriptBreakpoint BP;
		*Datagram << BP;

		FString OriginalFilename = BP.Filename;
		BP.Filename = CanonizeFilename(BP.Filename);
		
		auto& Manager = FAngelscriptManager::Get();
		auto ModuleDesc = Manager.GetModuleByFilenameOrModuleName(BP.Filename, BP.ModuleName);
                                                                                              
        if (Private::DebugAccess().Enabled.load(std::memory_order_acquire))
        {
            ModuleDesc = ResolveDebugBreakpointModule(Manager, BP.Filename, MoveTemp(ModuleDesc));
            if (!ModuleDesc.IsValid() || !ModuleDesc->ScriptModule) return;
            auto View = AccessRead.View;
            View.Scope = EDebugAccessScope::Script;
            View.ModuleGenerationId = { ModuleDesc->ModuleName,
                Private::GetModuleGeneration(static_cast<asCModule*>(ModuleDesc->ScriptModule)) };
            View.SourceIdentity.Reset();
            for (const auto& Section : ModuleDesc->Code)
                if (FPaths::IsSamePath(BP.Filename, Section.AbsoluteFilename))
                    { View.SourceIdentity = Section.AbsoluteFilename; break; }
            if (!Private::AllowDebugRead(View) || !Private::AllowDebugModule(ModuleDesc->ScriptModule)) return;
            AccessRead.View = View;
        }
                                                                                            


		// If the module wasn't found, use the filename as a fallback so the rest of the
		// breakpoint bookkeeping logic has an FFileBreakpoints struct to use.
		const FString& Key = ModuleDesc.IsValid() ? ModuleDesc->ModuleName : BP.Filename;
		TSharedPtr<FFileBreakpoints>& Active = Breakpoints.FindOrAdd(Key);
		if (!Active.IsValid())
		{
			Active = MakeShared<FFileBreakpoints>();
		}

		int32 WantedLine = BP.LineNumber;
		int32 CodeLine = -1;

		// Find the next code line in the specified file
		if (!ModuleDesc.IsValid())
		{
			UE_LOG(Angelscript, Warning, TEXT("Breakpoint on file '%s' could not find module to detect code from. Filename was canonized to '%s'."),
				*OriginalFilename, *BP.Filename);
			CodeLine = WantedLine;
		}
		else
		{
			Active->Module = ModuleDesc;

			asCModule* FoundModule = (asCModule*)ModuleDesc->ScriptModule;
			if (FoundModule != nullptr)
			{
				FoundModule->hasBreakPoints = true;
				int32 BestLine = -1;

				// Find the script function that is closest after this line
				for (int32 i = 0, Count = FoundModule->scriptFunctions.GetLength(); i < Count; ++i)
				{
					asCScriptFunction* Func = FoundModule->scriptFunctions[i];
					int32 LineInFunc = Func->FindNextLineWithCode(WantedLine);
					if (LineInFunc == -1)
						continue;
					if (LineInFunc < WantedLine)
						continue;

					if (BestLine == -1 || (LineInFunc - WantedLine) < (BestLine - WantedLine))
						BestLine = LineInFunc;
				}

				if (BestLine != -1)
				{
					CodeLine = BestLine;
				}
				else
				{
					// If we can't delete the breakpoint fallback to setting it anyway
					if (BP.Id != -1)
						CodeLine = -1;
					else
						CodeLine = WantedLine;
				}
			}
			else
			{
				// Fall back to trying the breakpoint at the exact line
				CodeLine = WantedLine;
			}
		}

		// Add the breakpoint
		if (CodeLine != -1)
		{
                                                                                              
            if (Private::CurrentDebugRead())
            {
                DebugSessionBreakpoints.FindOrAdd(AccessRead.View.SessionId).FindOrAdd(Key).Add(CodeLine);
                DebugBreakpointViews.FindOrAdd(AccessRead.View.SessionId).Add(Key, AccessRead.View);
            }
                                                                                            

			if (!Active->Lines.Contains(CodeLine))
			{
				Active->Lines.Add(CodeLine);
				BreakpointCount += 1;
			}

			if (CodeLine != WantedLine && BP.Id != -1)
			{
				// We changed the code line that this breakpoint is on so
				// send a changed event back
				FAngelscriptBreakpoint ChangedBP;
				ChangedBP.Filename = OriginalFilename;
				ChangedBP.LineNumber = CodeLine;
				ChangedBP.Id = BP.Id;
				SendMessageToClient(Client, EDebugMessageType::SetBreakpoint, ChangedBP);
			}
		}
		else
		{
			// Code line already had a breakpoint or is impossible to find, send a breakpoint removal message back
			if (BP.Id != -1)
			{
				FAngelscriptBreakpoint ChangedBP;
				ChangedBP.Filename = OriginalFilename;
				ChangedBP.LineNumber = -1;
				ChangedBP.Id = BP.Id;
				SendMessageToClient(Client, EDebugMessageType::SetBreakpoint, ChangedBP);
			}
		}
	}
	else if (MessageType == EDebugMessageType::SetDataBreakpoints)
	{
		FAngelscriptDataBreakpoints BP;
		*Datagram << BP;
		DataBreakpoints = BP.Breakpoints;

		UpdateDataBreakpoints();
	}
	else if (MessageType == EDebugMessageType::ClearDataBreakpoints)
	{
		ClearAllDataBreakpoints();
	}
	else if (MessageType == EDebugMessageType::EngineBreak)
	{
                                                                                              
        if (Private::CurrentDebugRead())
        {
            auto View = AccessRead.View;
            View.Scope = EDebugAccessScope::Native;
            if (!Private::AllowDebugRead(View)) return;
        }
                                                                                            

		if (bIsPaused)
		{
			UE_DEBUG_BREAK();
			bIsPaused = false;
		}
	}
	else if (MessageType == EDebugMessageType::RequestVariables)
	{
		FString Path;
		*Datagram << Path;

		FAngelscriptVariables Vars;
		FDebuggerScope Scope;

		if (GetDebuggerScope(Path, Scope))
		{
			for (auto& Value : Scope.Values)
			{
				FAngelscriptVariable Var;
				Var.Name = Value.Name;
				Var.Value = Value.Value;
				Var.Type = Value.Type;
				Var.ValueAddress = reinterpret_cast<uint64>(Value.GetAddressToMonitor());
				Var.ValueSize = Value.GetAddressToMonitorValueSize();
				Var.bHasMembers = Value.bHasMembers;

				Vars.Variables.Add(Var);
			}
		}

		SendMessageToClient(Client, EDebugMessageType::Variables, Vars);
	}
	else if (MessageType == EDebugMessageType::RequestEvaluate)
	{
		FString Path;
		*Datagram << Path;

		int32 DefaultFrame;
		*Datagram << DefaultFrame;

		FAngelscriptVariable Var;
		FDebuggerValue Value;

		if (GetDebuggerValue(Path, Value, &DefaultFrame))
		{
			Var.Name = Value.Name;
			Var.Value = Value.Value;
			Var.Type = Value.Type;
			Var.ValueAddress = reinterpret_cast<uint64>(Value.GetAddressToMonitor());
			Var.ValueSize = Value.GetAddressToMonitorValueSize();
			Var.bHasMembers = Value.bHasMembers;
		}

		SendMessageToClient(Client, EDebugMessageType::Evaluate, Var);
	}
	else if (MessageType == EDebugMessageType::GoToDefinition)
	{
		FAngelscriptGoToDefinition GoTo;
		*Datagram << GoTo;

		GoToDefinition(GoTo);
	}
	else if (MessageType == EDebugMessageType::BreakOptions)
	{
		FAngelscriptBreakOptions Options;
		*Datagram << Options;

		BreakOptions.Empty();
		for (auto Filter : Options.Filters)
			BreakOptions.Add(FName(*Filter));
		BreakOptions.Add(FName("break:any"));
	}
	else if (MessageType == EDebugMessageType::RequestBreakFilters)
	{
                                                                                              
        if (Private::CurrentDebugRead())
        {
            auto View = AccessRead.View;
            View.Phase = EDebugAccessPhase::Read;
            if (!Private::AllowDebugRead(View)) return;
            AccessRead.View = View;
        }
                                                                                            

		TMap<FName, FString> FilterList;
		FAngelscriptCodeModule::GetDebugBreakFilters().ExecuteIfBound(FilterList);

		FAngelscriptBreakFilters Filters;
		for (auto& Elem : FilterList)
		{
			Filters.Filters.Add(Elem.Key.ToString());
			Filters.FilterTitles.Add(Elem.Value);
		}

		SendMessageToClient(Client, EDebugMessageType::BreakFilters, Filters);
	}
	else if (MessageType == EDebugMessageType::StopPIE)
	{
		bIsPaused = false;
		bBreakNextScriptLine = false;

		ConditionBreakFrame = -1;
		ConditionBreakFunction = nullptr;

#if WITH_EDITOR
		GEditor->RequestEndPlayMap();
#endif

		FAngelscriptManager::Get().UpdateLineCallbackState();
	}
	else if (MessageType == EDebugMessageType::FindAssets)
	{
		FAngelscriptFindAssets AssetList;
		*Datagram << AssetList;

		UASClass* BaseClass = nullptr;
		auto ClassDesc = FAngelscriptManager::Get().GetClass(AssetList.ClassName);
		if (ClassDesc.IsValid() && Cast<UASClass>(ClassDesc->Class) != nullptr)
			BaseClass = Cast<UASClass>(ClassDesc->Class);
                                                                                              
        if (!Private::AllowDebugOwner(BaseClass)) return;
                                                                                            
		FAngelscriptCodeModule::GetDebugListAssets().Broadcast(AssetList.Assets, BaseClass);
	}
	else if (MessageType == EDebugMessageType::CreateBlueprint)
	{
		FAngelscriptCreateBlueprint CreateBlueprint;
		*Datagram << CreateBlueprint;

		auto ClassDesc = FAngelscriptManager::Get().GetClass(CreateBlueprint.ClassName);
		if (ClassDesc.IsValid() && Cast<UASClass>(ClassDesc->Class) != nullptr)
		{
                                                                                              
            if (!Private::AllowDebugOwner(ClassDesc->Class)) return;
                                                                                            
			FAngelscriptCodeModule::GetEditorCreateBlueprint().Broadcast(Cast<UASClass>(ClassDesc->Class));
		}
		else
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(
				FString::Printf(
					TEXT("Cannot create blueprint/asset: class %s does not exist.\nHas the script file been saved?"),
					*CreateBlueprint.ClassName)
			));
		}
	}
	else if (MessageType == EDebugMessageType::Disconnect)
	{
		Client->Close();
	}
}

void FAngelscriptDebugServer::ReapplyBreakpoints()
{
                                                                                              
    if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
    {
        TArray<TPair<FSocket*, FString>> Stale;
        for (const auto& Session : DebugSessions)
            if (const auto* Views = DebugBreakpointViews.Find(Session.Value))
                for (const auto& Item : *Views)
                    if (!IsDebugIdentityLive(Item.Value)) Stale.Emplace(Session.Key, Item.Key);
        for (const auto& Item : Stale) ClearDebugSessionBreakpoints(Item.Key, &Item.Value);
    }
                                                                                            
	auto& Manager = FAngelscriptManager::Get();
	for (auto& BreakpointElem : Breakpoints)
	{
		auto FileBreakpoints = BreakpointElem.Value;
		if (FileBreakpoints->Lines.Num() == 0)
		{
			FileBreakpoints->Module = nullptr;
		}
		else
		{
			auto ModuleDesc = Manager.GetModuleByModuleName(BreakpointElem.Key);
			FileBreakpoints->Module = ModuleDesc;

			if (ModuleDesc.IsValid())
			{
				auto* ScriptModule = (asCModule*)ModuleDesc->ScriptModule;
				if (ScriptModule != nullptr)
					ScriptModule->hasBreakPoints = true;
			}
		}
	}
}

void FAngelscriptDebugServer::ClearAllBreakpoints()
{
                                                                                              
    DebugSessionBreakpoints.Empty();
    DebugBreakpointViews.Empty();
                                                                                            
	for (auto& Elem : Breakpoints)
	{
		if (Elem.Value->Module.IsValid())
		{
			auto* Module = (asCModule*)Elem.Value->Module->ScriptModule;
			if (Module != nullptr)
				Module->hasBreakPoints = false;
		}
	}
	Breakpoints.Empty();
	SectionBreakpoints.Empty();
	BreakpointCount = 0;

	// Clear all Data Breakpoints as well
	ClearAllDataBreakpoints();
}

void FAngelscriptDebugServer::ClearAllDataBreakpoints()
{
	DataBreakpoints.Reset();
	UpdateDataBreakpoints();
}

void FAngelscriptDebugServer::UpdateDataBreakpoints()
{
#if PLATFORM_WINDOWS && WITH_AS_DEBUGSERVER
	{
		DataBreakpoint_Windows::FUpdateDebugRegisterThread UpdateDebugRegisters(DataBreakpoint_Windows::GetThreadAgnosticCurrentThreadHandle(), DataBreakpoints);
	}
#endif

	FAngelscriptManager::Get().UpdateLineCallbackState();
}

void FAngelscriptDebugServer::GoToDefinition(const FAngelscriptGoToDefinition GoTo)
{
#if WITH_EDITOR
	auto* Engine = FAngelscriptManager::Get().Engine;
	UE_LOG(Angelscript, Warning, TEXT("GoToDefinition: [%s, %s]"), *GoTo.TypeName, *GoTo.SymbolName);


	asIScriptFunction* ScriptFunction = nullptr;

	// Global functions in a namespace
	if (ScriptFunction == nullptr && GoTo.TypeName.StartsWith(TEXT("__")))
	{
		FString Namespace = GoTo.TypeName.Mid(2);

		auto AnsiNamespace = StringCast<ANSICHAR>(*Namespace);
		auto AnsiSymbol = StringCast<ANSICHAR>(*GoTo.SymbolName);

		int32 FuncCount = Engine->GetGlobalFunctionCount();
		for (int32 i = 0; i < FuncCount; ++i)
		{
			asIScriptFunction* Func = Engine->GetGlobalFunctionByIndex(i);
			if (FCStringAnsi::Strcmp(Func->GetNamespace(), AnsiNamespace.Get()) == 0
				&& FCStringAnsi::Strcmp(Func->GetName(), AnsiSymbol.Get()) == 0)
			{
				ScriptFunction = Func;
				break;
			}
		}
	}

	// Lookups of functions in C++ bound types
	asITypeInfo* TypeInfo = Engine->GetTypeInfoByName(TCHAR_TO_ANSI(*GoTo.TypeName));
	if (TypeInfo != nullptr && ScriptFunction == nullptr)
	{
		auto AnsiSymbol = StringCast<ANSICHAR>(*GoTo.SymbolName);
		int32 Methods = TypeInfo->GetMethodCount();
		for (int32 i = 0; i < Methods; ++i)
		{
			asIScriptFunction* Method = TypeInfo->GetMethodByIndex(i);
			if (FCStringAnsi::Strcmp(Method->GetName(), AnsiSymbol.Get()) == 0)
			{
				ScriptFunction = Method;
				break;
			}
		}
	}

	if (ScriptFunction != nullptr)
	{
                                                                                              
        if (!AngelscriptCoreExtensionPoints::Private::AllowDebugFunction(ScriptFunction)) return;
                                                                                            
		UFunction* UnrealFunction = FAngelscriptDocs::LookupAngelscriptFunction(ScriptFunction->GetId());
		if (UnrealFunction != nullptr)
		{
			FSourceCodeNavigation::NavigateToFunction(UnrealFunction);
			return;
		}
	}

	// Could be a property inside a class
	if (TypeInfo != nullptr)
	{
		FAngelscriptTypeUsage Type = FAngelscriptTypeUsage::FromTypeId(TypeInfo->GetTypeId());
		if (Type.IsValid())
		{
			UClass* AssociatedClass = Type.GetClass();
			if (AssociatedClass != nullptr)
			{
                                                                                              
				if (!AngelscriptCoreExtensionPoints::Private::AllowDebugOwner(AssociatedClass)) return;
                                                                                            
				FProperty* Property = AssociatedClass->FindPropertyByName(*GoTo.SymbolName);
				if (Property != nullptr)
				{
					FSourceCodeNavigation::NavigateToProperty(Property);
					return;
				}
			}
		}
	}

	// Direct type lookups
	asITypeInfo* SymbolTypeInfo = Engine->GetTypeInfoByName(TCHAR_TO_ANSI(*GoTo.SymbolName));
	if (SymbolTypeInfo != nullptr)
	{
		FAngelscriptTypeUsage SymbolType = FAngelscriptTypeUsage::FromTypeId(SymbolTypeInfo->GetTypeId());
		if (SymbolType.IsValid())
		{
			UClass* AssociatedClass = SymbolType.GetClass();
			if (AssociatedClass != nullptr)
			{
				FSourceCodeNavigation::NavigateToClass(AssociatedClass);
				return;
			}
		}
	}
#endif
}

FString FAngelscriptDebugServer::CanonizeFilename(const FString& Filename)
{
	return Filename.Replace(TEXT("\\"), TEXT("/"));
}

void FAngelscriptDebugServer::SendCallStack(FSocket* Client)
{
                                                                                              
    using namespace AngelscriptCoreExtensionPoints;
    Private::FDebugReadScope AccessRead(DebugView(Client, EDebugMessageType::CallStack, EDebugAccessPhase::Read));
    TArray<FDebugFrame>* Frames = nullptr;
    if (Private::CurrentDebugRead())
    {
        Frames = &DebugFrames.FindOrAdd(AccessRead.View.SessionId);
        Frames->Reset();
    }
                                                                                            

	FAngelscriptCallStack Stack;

	auto* Context = (asCContext*)asGetActiveContext();
	if (Context != nullptr)
	{
		int32 StackSize = Context->GetCallstackSize();

#if DO_BLUEPRINT_GUARD
		auto* BPStack = FBlueprintContextTracker::TryGet();
		int BPStackIndex = 0;
#endif

		for (int32 i = StackSize-1; i >= 0; --i)
		{
			auto* ScriptFunction = (asCScriptFunction*)Context->GetFunction(i);

			FAngelscriptCallFrame Frame;

			// Append any blueprint stack frames if we have them
#if DO_BLUEPRINT_GUARD
			int BPFrame = Context->GetBlueprintCallstackFrame(i);
			for (; BPStackIndex < BPFrame; ++BPStackIndex)
			{
				if (BPStack == nullptr)
					continue;

				auto StackView = BPStack->GetCurrentScriptStack();
				if (!StackView.IsValidIndex(BPStackIndex))
					continue;

				UFunction* Function = StackView[BPStackIndex]->Node;
                                                                                              
                auto FrameAccess = AccessRead.View;
                FrameAccess.Scope = EDebugAccessScope::Native;
                if (Frames && !Private::AllowDebugRead(FrameAccess)) continue;
                                                                                            

                                                                                                                             
#if 0
                                                                                                                           
				if (Function == nullptr || Function->HasAnyFunctionFlags(FUNC_RuntimeGenerated))
                                                                                                                        
#endif
				if (Function == nullptr
					|| IsAngelscriptRuntimeGeneratedFunction(Function))
                                                                                                                      
					continue;

				if (Function->HasAnyFunctionFlags(FUNC_UbergraphFunction))
				{
					if (BPStackIndex > 0)
						continue;

					Frame.Name = FString::Printf(TEXT("(BP) %s Graph"), *Function->GetOuter()->GetName());
				}
				else
				{
#if WITH_EDITOR
					Frame.Name = FString::Printf(TEXT("(BP) %s"), *Function->GetDisplayNameText().ToString());
#else
					Frame.Name = FString::Printf(TEXT("(BP) %s"), *Function->GetName());
#endif
			}

				Frame.Source = FString::Printf(TEXT("::%s"), *Function->GetOuter()->GetName());
				if (AngelscriptDebugServer::DebugAdapterVersion >= 1)
					Frame.ModuleName = TEXT("");
				Stack.Frames.Insert(Frame, 0);
                                                                                              
                if (Frames) Frames->Insert({ 0x10000000 | BPStackIndex, Context, Function, FrameAccess }, 0);
                                                                                            

			}
#endif

			// Append the script stack frame
			if (ScriptFunction != nullptr)
			{
                                                                                              
                auto FrameAccess = Private::DebugFunctionView(ScriptFunction, AccessRead.View);
                if (Frames && (!IsDebugIdentityLive(FrameAccess) || !Private::AllowDebugRead(FrameAccess))) continue;
                if (Frames && ScriptFunction->GetObjectType() && !Private::AllowDebugType(ScriptFunction->GetObjectType())) continue;
                                                                                            


                                                                                                     
				if (ScriptFunction->traits.GetTrait(asTRAIT_GENERATED_FUNCTION) && !ScriptFunction->userMappedGeneratedFunction)
                                                                                                   
				{
					continue;
				}

				if (ScriptFunction->GetFuncType() == asEFuncType::asFUNC_SYSTEM)
				{
					FString FunctionName = ANSI_TO_TCHAR(ScriptFunction->GetName());
					if (!FunctionName.StartsWith(TEXT("__")))
					{
						Frame.Name = FString::Printf(TEXT("(C++) %s"), *FunctionName);
						if (ScriptFunction->GetObjectType() != nullptr)
							Frame.Source = FString::Printf(TEXT("::%s"), ANSI_TO_TCHAR(ScriptFunction->GetObjectType()->GetName()));
						else
							Frame.Source = FString::Printf(TEXT("::%s"), ANSI_TO_TCHAR(ScriptFunction->GetNamespace()));
						if (AngelscriptDebugServer::DebugAdapterVersion >= 1)
							Frame.ModuleName = TEXT("");

						Stack.Frames.Insert(Frame, 0);
                                                                                              
                    if (Frames) Frames->Insert({ i, Context, ScriptFunction, FrameAccess }, 0);
                                                                                            


					}
				}
				else
				{
					Frame.Name = ANSI_TO_TCHAR(ScriptFunction->GetName());

					const char* SectionName = nullptr;
					Frame.LineNumber = Context->GetLineNumber(i, nullptr, &SectionName);
					Frame.Source = SectionName ? ANSI_TO_TCHAR(SectionName) : TEXT("");
                                                                                              
                    // Script sections may be relative to the Editor, not the adapter's working directory.
                    if (Private::DebugAccess().Enabled.load(std::memory_order_acquire)
                        && Frames && !Frame.Source.IsEmpty() && FPaths::IsRelative(Frame.Source))
                        Frame.Source = FPaths::ConvertRelativePathToFull(Frame.Source);
                                                                                            

					if (AngelscriptDebugServer::DebugAdapterVersion >= 1)
						Frame.ModuleName = ScriptFunction->GetModuleName() ? ANSI_TO_TCHAR(ScriptFunction->GetModuleName()) : TEXT("");

					Stack.Frames.Insert(Frame, 0);
                                                                                              
                    if (Frames) Frames->Insert({ i, Context, ScriptFunction, FrameAccess }, 0);
                                                                                            
				}
			}
		}
	}

	SendMessageToClient(Client, EDebugMessageType::CallStack, Stack);
}

void FAngelscriptDebugServer::BroadcastDebugDatabase()
{
	for (FSocket* Client : ClientsThatWantDebugDatabase)
	{
		SendDebugDatabase(Client);
	}
}

void FAngelscriptDebugServer::SendDebugDatabase(FSocket* Client)
{
                                                                                              
    using namespace AngelscriptCoreExtensionPoints;
    Private::FDebugReadScope AccessRead(DebugView(Client, EDebugMessageType::DebugDatabase, EDebugAccessPhase::Read));
    if (Private::CurrentDebugRead() && (!ClientsThatWantDebugDatabase.Contains(Client)
        || !Private::AllowDebugRead(AccessRead.View))) return;
                                                                                            
                                                                                              
    GenerateDebugDatabase([&](EDebugMessageType Type, TArray<uint8>& Body)
    {
        TArray<AngelscriptCoreExtensionPoints::FDebugAccessView> AccessReads;
        if (!AuthorizePublish(Client, Type, AccessReads)) return;
        FQueuedMessage& Msg = QueuedSends.FindOrAdd(Client).Emplace_GetRef();
        FMemoryWriter Writer(Msg.Buffer);
        int32 Length = Body.Num();
        uint8 TypeByte = uint8(Type);
        Writer << Length;
        Writer << TypeByte;
        Msg.Buffer.Append(Body);
        if (!AccessReads.IsEmpty())
        {
            Msg.Access = MakeUnique<FQueuedAccess>();
            Msg.Access->Session = DebugSessions.FindRef(Client);
            Msg.Access->Epoch = AngelscriptCoreExtensionPoints::Private::DebugAccess().Epoch;
            Msg.Access->Reads = MoveTemp(AccessReads);
        }
        TrySendingMessages(Client);
    });
    SendAssetDatabase(Client);
}

#if WITH_EDITOR && WITH_AS_DEBUGSERVER
bool FAngelscriptDebugServer::WriteDebugDatabase(const FString& Filename)
{
    TUniquePtr<FArchive> Output(IFileManager::Get().CreateFileWriter(*Filename));
    if (!Output) return false;
    GenerateDebugDatabase([&](EDebugMessageType Type, TArray<uint8>& Body)
    {
        int32 Length = Body.Num();
        uint8 TypeByte = uint8(Type);
        *Output << Length;
        *Output << TypeByte;
        Output->Serialize(Body.GetData(), Body.Num());
    });
    return Output->Close() && !Output->IsError();
}
#endif

void FAngelscriptDebugServer::GenerateDebugDatabase(TFunctionRef<void(EDebugMessageType, TArray<uint8>&)> Send)
{
    using namespace AngelscriptCoreExtensionPoints;
    auto SendMessage = [&](EDebugMessageType Type, auto& Message)
    {
        TArray<uint8> Body;
        FMemoryWriter Writer(Body);
        Writer << Message;
        Send(Type, Body);
    };
                                                                                            
	double StartTime = FPlatformTime::Seconds();

	auto* ScriptEngine = FAngelscriptManager::Get().Engine;

	FAngelscriptDebugDatabaseSettings DebugSettings;
	DebugSettings.bAutomaticImports = true;
	DebugSettings.bFloatIsFloat64 = GetDefault<UAngelscriptSettings>()->bScriptFloatIsFloat64;
	DebugSettings.bUseAngelscriptHaze = !!WITH_ANGELSCRIPT_HAZE;
	DebugSettings.bDeprecateStaticClass = GetDefault<UAngelscriptSettings>()->StaticClassDeprecation == EAngelscriptDeprecationMode::Deprecated;
	DebugSettings.bDisallowStaticClass = GetDefault<UAngelscriptSettings>()->StaticClassDeprecation == EAngelscriptDeprecationMode::Disallowed;
	DebugSettings.bExposeGlobalFunctions = GetDefault<UAngelscriptSettings>()->bExposeGlobalFunctionsToOtherScriptFiles;
	DebugSettings.bDeprecateActorGenerics = GetDefault<UAngelscriptSettings>()->DeprecateOldActorGenericMethods == EAngelscriptDeprecationMode::Deprecated;
	DebugSettings.bDisallowActorGenerics = GetDefault<UAngelscriptSettings>()->DeprecateOldActorGenericMethods == EAngelscriptDeprecationMode::Disallowed;
                                                                                              
    SendMessage(EDebugMessageType::DebugDatabaseSettings, DebugSettings);
                                                                                            

	auto Root = MakeShared<FJsonObject>();
	auto SendTypes = [&]()
	{
		FAngelscriptDebugDatabase DB;

		auto JsonWriter = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&DB.Database);
		FJsonSerializer::Serialize(Root, JsonWriter);

	                                                                                              
    SendMessage(EDebugMessageType::DebugDatabase, DB);
                                                                                            

		Root = MakeShared<FJsonObject>();
	};

                                                                                                   
	TArray<FDebugTypeAlias> AliasSnapshot;
	CollectDebugTypeAliases(AliasSnapshot);
	TMap<FString, TSet<FString>> AliasTargets;
	TMap<FString, TArray<FDebugTypeAlias>> AliasesByInternal;
	TSet<FString> ExistingNames;
	if (!AliasSnapshot.IsEmpty())
	{
		for (asUINT Index = 0; Index < ScriptEngine->GetObjectTypeCount(); ++Index)
		{
			const FString Name = ANSI_TO_TCHAR(ScriptEngine->GetObjectTypeByIndex(Index)->GetName());
			if (!Name.IsEmpty() && Name[0] != '_') ExistingNames.Add(Name);
		}
		for (asUINT Index = 0; Index < ScriptEngine->GetEnumCount(); ++Index)
			ExistingNames.Add(ANSI_TO_TCHAR(ScriptEngine->GetEnumByIndex(Index)->GetName()));
		for (asUINT ModuleIndex = 0; ModuleIndex < ScriptEngine->GetModuleCount(); ++ModuleIndex)
		{
			auto* Module = ScriptEngine->GetModuleByIndex(ModuleIndex);
			for (asUINT Index = 0; Index < Module->GetObjectTypeCount(); ++Index)
				ExistingNames.Add(ANSI_TO_TCHAR(Module->GetObjectTypeByIndex(Index)->GetName()));
			for (asUINT Index = 0; Index < Module->GetEnumCount(); ++Index)
				ExistingNames.Add(ANSI_TO_TCHAR(Module->GetEnumByIndex(Index)->GetName()));
		}
		for (const FDebugTypeAlias& Alias : AliasSnapshot)
			if (Alias.InternalName.StartsWith(TEXT("__")) && !Alias.PublicName.IsEmpty() && Alias.PublicName[0] != '_')
				AliasTargets.FindOrAdd(Alias.PublicName).Add(Alias.InternalName);
		for (const FDebugTypeAlias& Alias : AliasSnapshot)
		{
			const TSet<FString>* Targets = AliasTargets.Find(Alias.PublicName);
			if (!Targets) continue;
			if (ExistingNames.Contains(Alias.PublicName) || Targets->Num() != 1)
			{
				UE_LOG(Angelscript, Warning, TEXT("Debug type alias '%s' conflicts with another type; export skipped."), *Alias.PublicName);
				continue;
			}
			auto& Aliases = AliasesByInternal.FindOrAdd(Alias.InternalName);
			if (!Aliases.ContainsByPredicate([&](const FDebugTypeAlias& Other) { return Other.PublicName == Alias.PublicName; }))
				Aliases.Add(Alias);
		}
	}
	auto TranslateAliasNames = [&](const FString& Declaration)
	{
		if (AliasesByInternal.IsEmpty()) return Declaration;
		FString Result;
		for (int32 Begin = 0; Begin < Declaration.Len();)
		{
			if (!FChar::IsAlnum(Declaration[Begin]) && Declaration[Begin] != '_')
			{
				Result.AppendChar(Declaration[Begin++]);
				continue;
			}
			int32 End = Begin + 1;
			while (End < Declaration.Len() && (FChar::IsAlnum(Declaration[End]) || Declaration[End] == '_')) ++End;
			const FString Token = Declaration.Mid(Begin, End - Begin);
			const auto* Aliases = AliasesByInternal.Find(Token);
			Result += Aliases && Aliases->Num() == 1 ? (*Aliases)[0].PublicName : Token;
			Begin = End;
		}
		return Result;
	};
                                                                                                 

	auto GetDecl = [&](int TypeId, asDWORD* Flags = nullptr, bool bShowInRef = true) -> FString
	{
		if (TypeId == -1)
			return TEXT("?");

                                                                                              
        if (auto* Info = ScriptEngine->GetTypeInfoById(TypeId))
            if (!Private::AllowDebugType(Info)) return TEXT("?");
                                                                                            
		const char* DeclRaw = ScriptEngine->GetTypeDeclaration(TypeId);
		FString Decl = ANSI_TO_TCHAR(DeclRaw);
		if (Flags != nullptr)
		{
			if ((*Flags & asTM_CONST) == 0)
			{
				if((*Flags & asTM_INOUTREF) == asTM_INOUTREF)
					Decl += TEXT("&");
				else if((*Flags & asTM_INOUTREF) == asTM_OUTREF)
					Decl += TEXT("&out");
				else if((*Flags & asTM_INOUTREF) == asTM_INREF)
					Decl += TEXT("&in");
			}
		}
		                                                                                                   
		return TranslateAliasNames(Decl);
		                                                                                                 
	};

	TArray<TSharedPtr<FJsonValueObject>> Constructors;
	int32 UnsentCount = 0;


	auto MakeFuncDesc = [&](asCScriptFunction* ScriptFunction) -> TSharedPtr<FJsonObject>
	{
                                                                                              
        if (Private::CurrentDebugRead() && !Private::AllowDebugRead(
            Private::DebugFunctionView(ScriptFunction, Private::CurrentDebugRead()->View))) return nullptr;
        if (ScriptFunction->GetObjectType() && !Private::AllowDebugType(ScriptFunction->GetObjectType())) return nullptr;
                                                                                            
		auto FuncDesc = MakeShared<FJsonObject>();

		int32 ArgCount = ScriptFunction->GetParamCount();
		int32 HiddenParam = ((asCScriptFunction*)ScriptFunction)->CompileData->hiddenArgumentIndex;
		asCObjectType* ObjType = ((asCScriptFunction*)ScriptFunction)->objectType;

		asDWORD Flags;
		FString ReturnType = GetDecl(ScriptFunction->GetReturnTypeId(&Flags), &Flags);

		FString Name = ANSI_TO_TCHAR(ScriptFunction->GetName());
		if (Name.StartsWith(TEXT("__")))
			return nullptr;

		FuncDesc->SetStringField(TEXT("name"), Name);
		FuncDesc->SetStringField(TEXT("return"), ReturnType);

		if (ScriptFunction->GetObjectType() != nullptr && ScriptFunction->IsReadOnly())
			FuncDesc->SetBoolField(TEXT("const"), true);

		if (ScriptFunction->GetObjectType() != nullptr && ScriptFunction->IsProtected())
			FuncDesc->SetBoolField(TEXT("protected"), true);

		if (((asCScriptFunction*)ScriptFunction)->IsSetterAndOnlyValidDuringInitDefaults())
			FuncDesc->SetBoolField(TEXT("defaultsonly"), true);

		if (ScriptFunction->traits.GetTrait(asTRAIT_NOT_CALLABLE))
			FuncDesc->SetBoolField(TEXT("callable"), false);

		const FString& Doc = FAngelscriptDocs::GetUnrealDocumentation(ScriptFunction->GetId());
		if (Doc.Len() != 0)
			FuncDesc->SetStringField(TEXT("doc"), Doc);

		bool bParamsValid = true;
		bool bIsBlueprintEvent = false;

		UFunction* UnrealFunction = FAngelscriptDocs::LookupAngelscriptFunction(ScriptFunction->GetId());
		if (UnrealFunction != nullptr)
		{
			if (UnrealFunction->HasAnyFunctionFlags(FUNC_BlueprintEvent))
			{
				FuncDesc->SetBoolField(TEXT("event"), true);
				bIsBlueprintEvent = true;
			}

			if (UnrealFunction->HasAnyFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintPure))
			{
				FuncDesc->SetBoolField(TEXT("ufunction"), true);
			}

			if (Name != UnrealFunction->GetName())
				FuncDesc->SetStringField(TEXT("unrealname"), UnrealFunction->GetName());

#if WITH_EDITOR
			const FString& Keywords = UnrealFunction->GetMetaData(NAME_ScriptKeywords);
			if (Keywords.Len() != 0)
				FuncDesc->SetStringField(TEXT("keywords"), Keywords);

			TSharedPtr<FJsonObject> MetaObject;
			for (FName MetaTag : NAMES_InformedMeta)
			{
				const FString& MetaValue = UnrealFunction->GetMetaData(MetaTag);
				if (!MetaValue.IsEmpty())
				{
					if (!MetaObject.IsValid())
						MetaObject = MakeShared<FJsonObject>();
					MetaObject->SetStringField(MetaTag.ToString(), MetaValue);
				}
			}

			FuncDesc->SetObjectField(TEXT("meta"), MetaObject);
#endif
		}
		else
		{
			const TMap<FString, FString>* ScriptMeta = FAngelscriptDocs::GetScriptFunctionMeta(ScriptFunction->GetId());
			if (ScriptMeta != nullptr && !ScriptMeta->IsEmpty())
			{
				TSharedPtr<FJsonObject> MetaObject = MakeShared<FJsonObject>();
				for (auto MetaTag : *ScriptMeta)
					MetaObject->SetStringField(MetaTag.Key, MetaTag.Value);

				FuncDesc->SetObjectField(TEXT("meta"), MetaObject);
			}
		}

		TArray<TSharedPtr<FJsonValue>> ArgDesc;
		for (int32 ArgIndex = 0; ArgIndex < ArgCount; ++ArgIndex)
		{
			if (ArgIndex == HiddenParam)
				continue;

			const char* ParamNameRaw;
			const char* ParamDefaultRaw;
			asDWORD ParamFlags;
			int ParamType;

			ScriptFunction->GetParam(ArgIndex, &ParamType, &ParamFlags, &ParamNameRaw, &ParamDefaultRaw);

			// Ignore parameters starting with __, these are usually internal only
			//  We don't need to check string length, because there would be a null in the first char
			if (ParamNameRaw != nullptr && ParamNameRaw[0] == '_' && ParamNameRaw[1] == '_')
				continue;

			auto& ScriptParam = ((asCScriptFunction*)ScriptFunction)->parameterTypes[ArgIndex];
			if (ScriptParam.GetTokenType() == ttQuestion)
			{
				auto ParamDesc = MakeShared<FJsonObject>();
				ParamDesc->SetStringField(TEXT("name"), ANSI_TO_TCHAR(ParamNameRaw));
				ParamDesc->SetStringField(TEXT("type"), TEXT("?"));
				ArgDesc.Add(MakeShared<FJsonValueObject>(ParamDesc));
				continue;
			}

			if (ParamType == -1)
			{
				bParamsValid = false;
				break;
			}

			auto ParamDesc = MakeShared<FJsonObject>();

			if (ParamNameRaw != nullptr)
			{
				FString ParamName = ANSI_TO_TCHAR(ParamNameRaw);
				ParamDesc->SetStringField(TEXT("name"), ParamName);
			}

			if (ParamDefaultRaw != nullptr)
			{
				FString ParamDefault = ANSI_TO_TCHAR(ParamDefaultRaw);
				if (ParamDefault.Len() != 0)
					ParamDesc->SetStringField(TEXT("default"), ParamDefault);
			}

			FString Decl = GetDecl(ParamType, &ParamFlags);

			// Check if we should add an &in to the type
			if ((ParamFlags & (asTM_INOUTREF | asTM_CONST)) == (asTM_INREF | asTM_CONST) && ObjType != nullptr && ObjType->templateSubTypes.GetLength() == 0)
				Decl = TEXT("const ") + Decl + TEXT("&in");

			if (bIsBlueprintEvent)
			{
				// Even if float is float64, we still want float32s expressed as 'float' in blueprint events,
				// the calling code will automatically extend unreal's float32 to a float64.
				if (ParamType == asTYPEID_FLOAT32 && (ParamFlags & asTM_INOUTREF) == 0)
					Decl = TEXT("float");
			}

			ParamDesc->SetStringField(TEXT("type"), Decl);

			ArgDesc.Add(MakeShared<FJsonValueObject>(ParamDesc));
		}

		FuncDesc->SetArrayField(TEXT("args"), ArgDesc);

		if (ScriptFunction->CompileData->determinesOutputTypeArgumentIndex != -1)
		{
			if (ScriptFunction->CompileData->hiddenArgumentIndex != -1 && ScriptFunction->CompileData->hiddenArgumentIndex < ScriptFunction->CompileData->determinesOutputTypeArgumentIndex)
				FuncDesc->SetNumberField(TEXT("outputTypeIndex"), ScriptFunction->CompileData->determinesOutputTypeArgumentIndex-1);
			else
				FuncDesc->SetNumberField(TEXT("outputTypeIndex"), ScriptFunction->CompileData->determinesOutputTypeArgumentIndex);
		}

		if (!ScriptFunction->IsProperty())
			FuncDesc->SetBoolField(TEXT("isProperty"), false);

		if (!bParamsValid)
			return nullptr;
		else
			return FuncDesc;
	};

	int32 TypeCount = ScriptEngine->GetObjectTypeCount();
	for (int32 TypeIndex = 0; TypeIndex < TypeCount; ++TypeIndex)
	{
		auto* ScriptType = ScriptEngine->GetObjectTypeByIndex(TypeIndex);
                                                                                              
        if (!Private::AllowDebugType(ScriptType)) continue;
                                                                                            

		FString TypeName = ANSI_TO_TCHAR(ScriptType->GetName());
		int32 ClassTypeId = ScriptType->GetTypeId();
		UnsentCount += 1;

		                                                                                                   
		const TArray<FDebugTypeAlias>* ExportAliases = AliasesByInternal.Find(TypeName);
		if (TypeName.IsEmpty() || (TypeName[0] == '_' && !ExportAliases))
			continue;
		                                                                                                 

		auto TypeDesc = MakeShared<FJsonObject>();
		auto Properties = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Methods;

		int32 PropertyCount = ScriptType->GetPropertyCount();
		for (int32 PropertyIndex = 0; PropertyIndex < PropertyCount; ++PropertyIndex)
		{
			const char* Name;
			int TypeId;
			int Offset;
			ScriptType->GetProperty(PropertyIndex, &Name, &TypeId, nullptr, nullptr, &Offset);
			asCObjectProperty* ObjProp = ((asCObjectType*)ScriptType)->properties[PropertyIndex];
                                                                                              
            if (!Private::AllowDebugProperty(ScriptType, PropertyIndex)) continue;
                                                                                            


#if WITH_EDITOR
			if (ObjProp->isDeprecated)
				continue;
#endif

			FString Decl = GetDecl(TypeId);

			TArray<TSharedPtr<FJsonValue>> PropDesc;
			PropDesc.Add(MakeShared<FJsonValueString>(*Decl));

			int Flags = 0;
			if ((ObjProp->Writeable() || ObjProp->Readable()) && !ObjProp->Editable())
				Flags |= 0x1;
			else if (!(ObjProp->Writeable() || ObjProp->Readable()) && ObjProp->Editable())
				Flags |= 0x2;
			if (ObjProp->isProtected)
				Flags |= 0x4;
			if (Flags != 0)
				PropDesc.Add(MakeShared<FJsonValueNumber>(Flags));

			const FString& Doc = FAngelscriptDocs::GetUnrealDocumentationForProperty(ClassTypeId, Offset);

			// TODO: Remove the Flags check here once we can be reasonably certain everyone has updated vscode extension versions
			// It's needed because older versions of the vscode extension assume that the second input is a string
			if (Doc.Len() != 0 || Flags != 0)
				PropDesc.Add(MakeShared<FJsonValueString>(Doc));

			UnsentCount += 1;

			Properties->SetArrayField(ANSI_TO_TCHAR(Name), PropDesc);
		}


		int32 MethodCount = ScriptType->GetMethodCount();
		for (int32 MethodIndex = 0; MethodIndex < MethodCount; ++MethodIndex)
		{
			auto* ScriptFunction = (asCScriptFunction*)ScriptType->GetMethodByIndex(MethodIndex);
                                                                                              
            if (Private::CurrentDebugRead() && !Private::AllowDebugRead(
                Private::DebugFunctionView(ScriptFunction, Private::CurrentDebugRead()->View))) continue;
                                                                                            

			if (ScriptFunction == nullptr)
				continue;
			if (ScriptFunction->traits.GetTrait(asTRAIT_DEPRECATED))
				continue;

			if (ScriptFunction->traits.GetTrait(asTRAIT_GENERATED_FUNCTION))
			{
				FString PropertyName = ANSI_TO_TCHAR(ScriptFunction->GetName());
				int TypeId = -1;

				if (PropertyName.StartsWith(TEXT("Get")))
				{
					PropertyName = PropertyName.Mid(3);
					TypeId = ScriptEngine->GetTypeIdFromDataType(ScriptFunction->returnType);
				}
				else if (PropertyName.StartsWith(TEXT("Set")))
				{
					PropertyName = PropertyName.Mid(3);
					TypeId = ScriptEngine->GetTypeIdFromDataType(ScriptFunction->parameterTypes[0]);
				}

				if (TypeId == -1)
					continue;

				// If the property is already documented, don't add it again
				if (Properties->HasField(PropertyName))
					continue;

				// Document the generated accessor function as if it is a property, to be transparent
				// and match what is in C++
				FString Decl = GetDecl(TypeId);

				TArray<TSharedPtr<FJsonValue>> PropDesc;
				PropDesc.Add(MakeShared<FJsonValueString>(*Decl));

				const FString& Doc = FAngelscriptDocs::GetUnrealDocumentation(ScriptFunction->GetId());
				if (Doc.Len() != 0 )
					PropDesc.Add(MakeShared<FJsonValueString>(Doc));

				UnsentCount += 1;

				Properties->SetArrayField(PropertyName, PropDesc);
			}
			else
			{
				auto FuncDesc = MakeFuncDesc(ScriptFunction);
				if (FuncDesc.IsValid())
				{
					Methods.Add(MakeShared<FJsonValueObject>(FuncDesc));
					UnsentCount += 1;
				}
			}
		}

		int32 BehCount = ScriptType->GetBehaviourCount();
		for (int32 BehIndex = 0; BehIndex < BehCount; ++BehIndex)
		{
			asEBehaviours BehType;
			auto* ScriptFunction = (asCScriptFunction*)ScriptType->GetBehaviourByIndex(BehIndex, &BehType);
			if (ScriptFunction->traits.GetTrait(asTRAIT_DEPRECATED))
				continue;

			if ((ScriptType->GetFlags() & asOBJ_REF) != 0)
			{
				if (BehType != asEBehaviours::asBEHAVE_FACTORY)
					continue;
			}
			else
			{
				if (BehType != asEBehaviours::asBEHAVE_CONSTRUCT)
					continue;
			}

			auto FuncDesc = MakeFuncDesc(ScriptFunction);
			                                                                                                   
			if (FuncDesc.IsValid() && !ExportAliases)
			                                                                                                 
			{
				FuncDesc->SetStringField(TEXT("name"), TypeName);
				FuncDesc->SetStringField(TEXT("return"), TypeName);
				FuncDesc->SetBoolField(TEXT("isConstructor"), true);
				Constructors.Add(MakeShared<FJsonValueObject>(FuncDesc));
			}
		}

		if (ScriptType->GetSubTypeCount() != 0)
		{
			TArray<TSharedPtr<FJsonValue>> SubTypes;
			for (int32 i = 0, Count = ScriptType->GetSubTypeCount(); i < Count; ++i)
			{
				asITypeInfo* SubType = ScriptType->GetSubType(i);
                                                                                              
                if (!Private::AllowDebugType(SubType)) continue;
                                                                                            

				SubTypes.Add(MakeShared<FJsonValueString>(ANSI_TO_TCHAR(SubType->GetName())));
			}

			TypeDesc->SetArrayField(TEXT("subtypes"), SubTypes);
		}

		auto ASType = FAngelscriptTypeUsage::FromTypeId(ScriptType->GetTypeId());
		if (ASType.IsValid())
		{
			UClass* ClassPtr = ASType.GetClass();
			if (ClassPtr != nullptr)
			{
				UClass* SuperPtr = ClassPtr->GetSuperClass();
				while (SuperPtr != nullptr)
				{
					auto SuperType = FAngelscriptTypeUsage::FromClass(SuperPtr);
					if (SuperType.IsValid())
					{
                                                                                              
                        if (!Private::AllowDebugOwner(SuperPtr)) break;
                                                                                            
						                                                                                                   
						TypeDesc->SetStringField(TEXT("inherits"), TranslateAliasNames(SuperType.GetAngelscriptTypeName()));
						                                                                                                 
						break;
					}

					SuperPtr = SuperPtr->GetSuperClass();
				}
			}
		}

		if ((ScriptType->GetFlags() & asOBJ_VALUE) != 0)
			TypeDesc->SetBoolField(TEXT("isStruct"), true);

		const FString& TypeDoc = FAngelscriptDocs::GetUnrealDocumentationForType(ClassTypeId);
		if (TypeDoc.Len() != 0)
			TypeDesc->SetStringField(TEXT("doc"), TypeDoc);

		if (ScriptType->GetFlags() & asOBJ_REF)
		{
			UClass* UnrealClass = (UClass*)ScriptType->GetUserData();
			if (UnrealClass)
			{
#if WITH_EDITOR
				const FString& Keywords = UnrealClass->GetMetaData(NAME_ScriptKeywords);
				if (Keywords.Len() != 0)
					TypeDesc->SetStringField(TEXT("keywords"), Keywords);
#endif
			}
		}

		TypeDesc->SetObjectField(TEXT("properties"), Properties);
		TypeDesc->SetArrayField(TEXT("methods"), Methods);

		if (ScriptType->GetFlags() & asOBJ_TEMPLATE_SUBTYPE_COVARIANT)
			TypeDesc->SetBoolField(TEXT("template_covariant"), true);
		if (ScriptType->GetFlags() & asOBJ_TEMPLATE_INHERIT_SPECIALIZATIONS)
			TypeDesc->SetBoolField(TEXT("template_inherit_specializations"), true);

		                                                                                                   
		if (ExportAliases)
		{
			for (const FDebugTypeAlias& Alias : *ExportAliases)
			{
				auto PublicDesc = MakeShared<FJsonObject>();
				PublicDesc->Values = TypeDesc->Values;
				if (!Alias.ParentName.IsEmpty()) PublicDesc->SetStringField(TEXT("inherits"), Alias.ParentName);
				Root->SetObjectField(Alias.PublicName, PublicDesc);
			}
		}
		else
			Root->SetObjectField(TypeName, TypeDesc);
		                                                                                                 

		const bool bShouldSend = UnsentCount > 10;
		if (bShouldSend)
		{
			SendTypes();
			UnsentCount = 0;
		}
	}

	struct FNS
	{
		TArray<asCScriptFunction*> Functions;
		TArray<asCGlobalProperty*> Variables;
		TArray<TPair<FString,FString>> Enums;
		FString Keywords;
		FString Doc;
	};

	TMap<FString, FNS> NSFunctions;

	int32 GlobalFuncCount = ScriptEngine->GetGlobalFunctionCount();
	for (int32 GlobalFuncIndex = 0; GlobalFuncIndex < GlobalFuncCount; ++GlobalFuncIndex)
	{
		asCScriptFunction* Func = (asCScriptFunction*)ScriptEngine->GetGlobalFunctionByIndex(GlobalFuncIndex);
                                                                                              
        if (Private::CurrentDebugRead() && !Private::AllowDebugRead(
            Private::DebugFunctionView(Func, Private::CurrentDebugRead()->View))) continue;
                                                                                            

		if (Func->traits.GetTrait(asTRAIT_DEPRECATED))
			continue;
		NSFunctions.FindOrAdd(ANSI_TO_TCHAR(Func->GetNamespace())).Functions.Add(Func);
	}

	int32 GlobalVarCount = ScriptEngine->registeredGlobalProps.GetLength();
	for (int32 GlobalVarIndex = 0; GlobalVarIndex < GlobalVarCount; ++GlobalVarIndex)
	{
		asCGlobalProperty* Prop = ScriptEngine->registeredGlobalProps[GlobalVarIndex];
                                                                                              
        if (!Private::AllowDebugModule(Prop->module)) continue;
                                                                                            

		NSFunctions.FindOrAdd(ANSI_TO_TCHAR(Prop->nameSpace->GetName())).Variables.Add(Prop);
	}

	int32 EnumCount = ScriptEngine->GetEnumCount();
	for (int32 EnumIndex = 0; EnumIndex < EnumCount; ++EnumIndex)
	{
		auto* EnumType = (asCTypeInfo*)ScriptEngine->GetEnumByIndex(EnumIndex);
                                                                                              
        if (!Private::AllowDebugType(EnumType)) continue;
                                                                                            

		auto& NS = NSFunctions.FindOrAdd(ANSI_TO_TCHAR(EnumType->GetName()));
		UEnum* UnrealEnum = (UEnum*)EnumType->GetUserData();

		for (int32 i = 0, Count = EnumType->GetEnumValueCount(); i < Count; ++i)
		{
			int32 Value;
			const char* ValueName = EnumType->GetEnumValueByIndex(i, &Value);

			FString Doc;

#if WITH_EDITOR
			if (UnrealEnum != nullptr)
			{
				int32 ValueIndex = UnrealEnum->GetIndexByValue(Value);
				Doc = UnrealEnum->GetMetaData(TEXT("ToolTip"), ValueIndex);
			}
#endif

			NS.Enums.Add(TPair<FString,FString>(ANSI_TO_TCHAR(ValueName), Doc));
		}

		const FString& TypeDoc = FAngelscriptDocs::GetUnrealDocumentationForType(EnumType->GetTypeId());
		if (TypeDoc.Len() != 0)
			NS.Doc = TypeDoc;
	}

	for (auto& NS : NSFunctions)
	{
		auto NSDesc = MakeShared<FJsonObject>();

		auto Properties = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Methods;

		if (NS.Key.Len() == 0)
		{
			for (auto FuncDesc : Constructors)
			{
				Methods.Add(FuncDesc);
				UnsentCount += 1;
			}
		}
		
		for (asCScriptFunction* ScriptFunction : NS.Value.Functions)
		{
			auto FuncDesc = MakeFuncDesc(ScriptFunction);
			if (FuncDesc.IsValid())
			{
				Methods.Add(MakeShared<FJsonValueObject>(FuncDesc));
				UnsentCount += 1;
			}
		}

		for (asCGlobalProperty* GlobalProperty : NS.Value.Variables)
		{
			if (GlobalProperty->name[0] == '_')
				continue;

			FString Decl = GetDecl(ScriptEngine->GetTypeIdFromDataType(GlobalProperty->type));
			if (GlobalProperty->type.IsReadOnly())
				Decl = TEXT("const ") + Decl;

			TArray<TSharedPtr<FJsonValue>> PropDesc;
			PropDesc.Add(MakeShared<FJsonValueString>(Decl));

			const FString& Documentation = FAngelscriptDocs::GetDocumentationForGlobalVariable(GlobalProperty->id);
			if (!Documentation.IsEmpty())
				PropDesc.Add(MakeShared<FJsonValueString>(Documentation));

			UnsentCount += 1;

			Properties->SetArrayField(ANSI_TO_TCHAR(GlobalProperty->name.AddressOf()), PropDesc);
		}

		for (TPair<FString,FString>& EnumValue : NS.Value.Enums)
		{
			TArray<TSharedPtr<FJsonValue>> PropDesc;
			PropDesc.Add(MakeShared<FJsonValueString>(NS.Key));
			if (EnumValue.Value.Len() != 0)
				PropDesc.Add(MakeShared<FJsonValueString>(EnumValue.Value));
			UnsentCount += 1;

			Properties->SetArrayField(EnumValue.Key, PropDesc);
		}

		if (NS.Value.Enums.Num() != 0)
			NSDesc->SetBoolField(TEXT("isEnum"), true);
		if (NS.Value.Doc.Len() != 0)
			NSDesc->SetStringField(TEXT("doc"), NS.Value.Doc);
		if (NS.Value.Keywords.Len() != 0)
			NSDesc->SetStringField(TEXT("keywords"), NS.Value.Keywords);

		NSDesc->SetObjectField(TEXT("properties"), Properties);
		NSDesc->SetArrayField(TEXT("methods"), Methods);
		Root->SetObjectField(TEXT("__") + NS.Key, NSDesc);

		const bool bShouldSend = UnsentCount > 10;
		if (bShouldSend)
		{
			SendTypes();
			UnsentCount = 0;
		}
	}
	
	// Send over all template specialization functions
	for (auto& TemplateSpecializationElem : ScriptEngine->registeredTemplateSpecializationFunctions)
	{
		asCObjectType* ScriptType = TemplateSpecializationElem.Key;
                                                                                              
        if (!Private::AllowDebugType(ScriptType)) continue;
                                                                                            

		auto TypeDesc = MakeShared<FJsonObject>();
		auto Properties = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Methods;

		for (asCScriptFunction* ScriptFunction : TemplateSpecializationElem.Value)
		{
			auto FuncDesc = MakeFuncDesc(ScriptFunction);
			if (FuncDesc.IsValid())
			{
				Methods.Add(MakeShared<FJsonValueObject>(FuncDesc));
				UnsentCount += 1;
			}
		}

		asCDataType DataType = asCDataType::CreateType(ScriptType, false);
		FString TypeName = ANSI_TO_TCHAR(DataType.Format(nullptr).AddressOf());
		TypeDesc->SetObjectField(TEXT("properties"), Properties);
		TypeDesc->SetArrayField(TEXT("methods"), Methods);
		TypeDesc->SetBoolField(TEXT("templateSpecialization"), true);
		Root->SetObjectField(TypeName, TypeDesc);

		const bool bShouldSend = UnsentCount > 10;
		if (bShouldSend)
		{
			SendTypes();
			UnsentCount = 0;
		}
	}

	SendTypes();

	FEmptyMessage Message;
                                                                                              
    SendMessage(EDebugMessageType::DebugDatabaseFinished, Message);
                                                                                            

                                                                                              
    // Asset database is a separate protocol and is sent only by the live server.
                                                                                            

	double EndTime = FPlatformTime::Seconds();
	UE_LOG(Angelscript, Log, TEXT("Sending debug database took %.3g seconds"), (EndTime - StartTime));
}

void AddAssetToMessage(FAngelscriptAssetDatabase& Message, const FAssetData& AssetData)
{
	// Send blueprints that inherit from a script class
	FString NativeClassName;
	if (AssetData.GetTagValue(FBlueprintTags::NativeParentClassPath, NativeClassName))
	{
		if (NativeClassName.StartsWith("/Script/AngelscriptCode.ASClass'/Script/Angelscript."))
		{
			FString AssetPath = AssetData.PackageName.ToString();
			FString ClassName = FPackageName::ObjectPathToObjectName(NativeClassName.Mid(32, NativeClassName.Len() - 33));

			Message.Assets.Emplace(MoveTemp(AssetPath));
			Message.Assets.Emplace(MoveTemp(ClassName));
		}
	}
	else
	{
		// Send any actual instances of a script class (data assets)
		Message.Assets.Emplace(AssetData.PackageName.ToString());
		Message.Assets.Emplace(AssetData.AssetClassPath.GetAssetName().ToString());
	}
}

void FAngelscriptDebugServer::BindAssetRegistry()
{
	if (bAssetRegistryBound)
		return;
	bAssetRegistryBound = true;

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::Get().LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	TFunction<void()> BindAssetRegistryChanges = [this]()
	{
		FAssetRegistryModule& AssetRegistryModule = FModuleManager::Get().LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

		// Sign up to sending newly changed assets to the clients
                                                                                              
#if 0
		AssetRegistry.OnAssetAdded().AddLambda([this](const FAssetData& AssetData)
#endif
        AssetAddedHandle = AssetRegistry.OnAssetAdded().AddLambda([this](const FAssetData& AssetData)
                                                                                            
		{
                                                                                              
            if (!HasDebugAssetReaders()) return;
                                                                                            

			if (ClientsThatWantDebugDatabase.Num() == 0)
				return;
			// Skip external actor packages 
			if ((AssetData.PackageFlags & PKG_ContainsMapData) != 0)
				return;
			FAngelscriptAssetDatabase UpdateMessage;
			AddAssetToMessage(UpdateMessage, AssetData);

			for (auto* ConnectedClient : ClientsThatWantDebugDatabase)
				SendMessageToClient(ConnectedClient, EDebugMessageType::AssetDatabase, UpdateMessage);
		});
                                                                                              
#if 0
		AssetRegistry.OnAssetRemoved().AddLambda([this](const FAssetData& AssetData)
#endif
        AssetRemovedHandle = AssetRegistry.OnAssetRemoved().AddLambda([this](const FAssetData& AssetData)
                                                                                            
		{
                                                                                              
            if (!HasDebugAssetReaders()) return;
                                                                                            

			if (ClientsThatWantDebugDatabase.Num() == 0)
				return;
			// Skip external actor packages 
			if ((AssetData.PackageFlags & PKG_ContainsMapData) != 0)
				return;
			FAngelscriptAssetDatabase UpdateMessage;
			UpdateMessage.Assets.Emplace(AssetData.PackageName.ToString());
			UpdateMessage.Assets.Emplace(FString());

			for (auto* ConnectedClient : ClientsThatWantDebugDatabase)
				SendMessageToClient(ConnectedClient, EDebugMessageType::AssetDatabase, UpdateMessage);
		});
                                                                                              
#if 0
		AssetRegistry.OnAssetRenamed().AddLambda([this](const FAssetData& AssetData, const FString& OldObjectPath)
#endif
        AssetRenamedHandle = AssetRegistry.OnAssetRenamed().AddLambda([this](const FAssetData& AssetData, const FString& OldObjectPath)
                                                                                            
		{
                                                                                              
            if (!HasDebugAssetReaders()) return;
                                                                                            

			if (ClientsThatWantDebugDatabase.Num() == 0)
				return;
			// Skip external actor packages 
			if ((AssetData.PackageFlags & PKG_ContainsMapData) != 0)
				return;
			FAngelscriptAssetDatabase UpdateMessage;
			UpdateMessage.Assets.Emplace(OldObjectPath);
			UpdateMessage.Assets.Emplace(FString());
			AddAssetToMessage(UpdateMessage, AssetData);

			for (auto* ConnectedClient : ClientsThatWantDebugDatabase)
				SendMessageToClient(ConnectedClient, EDebugMessageType::AssetDatabase, UpdateMessage);
		});
	};

	if (AssetRegistry.IsLoadingAssets())
	{
		//  Send the registry as soon as it becomes available
                                                                                              
#if 0
		AssetRegistry.OnFilesLoaded().AddLambda([this, BindAssetRegistryChanges]()
#endif
        AssetsLoadedHandle = AssetRegistry.OnFilesLoaded().AddLambda([this, BindAssetRegistryChanges]()
                                                                                            
		{
			FAssetRegistryModule& AssetRegistryModule = FModuleManager::Get().LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
			IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

			// Send asset registry to all clients that want it
			for (auto* ConnectedClient : ClientsThatWantDebugDatabase)
				SendAssetDatabase(ConnectedClient);

			BindAssetRegistryChanges();
		});
	}
	else
	{
		// Already loaded, sign up to changes now
		BindAssetRegistryChanges();
	}
}

void FAngelscriptDebugServer::SendAssetDatabase(FSocket* Client)
{
                                                                                              
    if (!HasDebugAssetReaders()) return;
    AngelscriptCoreExtensionPoints::Private::FDebugReadScope AccessRead(
        DebugView(Client, EDebugMessageType::AssetDatabase, AngelscriptCoreExtensionPoints::EDebugAccessPhase::Read));
    if (AngelscriptCoreExtensionPoints::Private::CurrentDebugRead())
    {
        if (!AngelscriptCoreExtensionPoints::Private::AllowDebugRead(AccessRead.View)) return;
        auto Native = AccessRead.View;
        Native.Scope = AngelscriptCoreExtensionPoints::EDebugAccessScope::Native;
        if (!AngelscriptCoreExtensionPoints::Private::AllowDebugRead(Native)) return;
    }
                                                                                            
	FAssetRegistryModule& AssetRegistryModule = FModuleManager::Get().LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	if (!bAssetRegistryBound)
		BindAssetRegistry();

	if (AssetRegistry.IsLoadingAssets())
	{
		// Can't send asset registry yet, still loading
		return;
	}

	{
		FEmptyMessage InitMessage;
		SendMessageToClient(Client, EDebugMessageType::AssetDatabaseInit, InitMessage);
	}

	const FName ClassName_Blueprint("Blueprint");

	FAngelscriptAssetDatabase Message;
	AssetRegistry.EnumerateAllAssets([&](const FAssetData& AssetData) -> bool
	{
		// Skip external actor packages
		if ((AssetData.PackageFlags & PKG_ContainsMapData) != 0)
			return true;
		AddAssetToMessage(Message, AssetData);
		if (Message.Assets.Num() > 50)
		{
			SendMessageToClient(Client, EDebugMessageType::AssetDatabase, Message);
			Message.Assets.Reset();
		}
		return true;
                                                                                                
                                                                                                            
#if SOLOAS_UE_BEFORE(5, 5)
    }, true);
#else
	}, UE::AssetRegistry::EEnumerateAssetsFlags::OnlyOnDiskAssets);
#endif
// SOLOAS-COMPAT-END
                                                                                              

	if (Message.Assets.Num() != 0)
	{
		SendMessageToClient(Client, EDebugMessageType::AssetDatabase, Message);
		Message.Assets.Reset();
	}

	{
		FEmptyMessage FinishedMessage;
		SendMessageToClient(Client, EDebugMessageType::AssetDatabaseFinished, FinishedMessage);
	}
}

struct FExprElem
{
	FString Name;
	bool bIsSubscript = false;
};

static void ParseExpression(TArray<FExprElem>& Arr, const FString& Expr)
{
	int32 Pos = 0;
	int32 Len = Expr.Len();
	int32 TermStart = 0;

	int32 Depth = 0;
	while (Pos < Len)
	{
		auto Char = Expr[Pos];
		if (Char == '.')
		{
			if (Depth == 0)
			{
				if (TermStart != Pos)
				{
					FExprElem Elem;
					Elem.Name = Expr.Mid(TermStart, Pos - TermStart);
					Elem.bIsSubscript = false;
					Arr.Add(Elem);
				}

				TermStart = Pos + 1;
			}
		}
		else if (Char == '[')
		{
			if (Depth == 0)
			{
				if (TermStart != Pos)
				{
					FExprElem Elem;
					Elem.Name = Expr.Mid(TermStart, Pos - TermStart);
					Elem.bIsSubscript = false;
					Arr.Add(Elem);
				}

				TermStart = Pos + 1;
			}

			Depth += 1;
		}
		else if (Char == ']')
		{
			Depth -= 1;
			if (Depth == 0 && TermStart != Pos)
			{
				FExprElem Elem;
				Elem.Name = Expr.Mid(TermStart, Pos - TermStart);
				Elem.bIsSubscript = true;
				Arr.Add(Elem);

				TermStart = Pos + 1;
			}
		}

		++Pos;
	}

	if (TermStart != Pos)
	{
		FExprElem Elem;
		Elem.Name = Expr.Mid(TermStart, Pos - TermStart);
		Elem.bIsSubscript = false;
		Arr.Add(Elem);
	}
}

static const int FLAG_BlueprintFrame = 0x10000000;
int FAngelscriptDebugServer::ResolveDebuggerFrame(int DebuggerFrame)
{
                                                                                              
    if (auto* Read = AngelscriptCoreExtensionPoints::Private::CurrentDebugRead())
    {
        const auto* Frames = DebugFrames.Find(Read->View.SessionId);
        if (!Frames || !Frames->IsValidIndex(DebuggerFrame)) return -1;
        const auto& Frame = (*Frames)[DebuggerFrame];
        if (!IsDebugIdentityLive(Frame.View)) return -1;
        auto* Context = asGetActiveContext();
        if (Context != Frame.Context) return -1;
        if ((Frame.Frame & 0x10000000) == 0 && (!Context || Frame.Frame >= int(Context->GetCallstackSize())
            || Context->GetFunction(Frame.Frame) != Frame.Function)) return -1;
#if DO_BLUEPRINT_GUARD
        if ((Frame.Frame & 0x10000000) != 0)
        {
            auto* BPStack = FBlueprintContextTracker::TryGet();
            const int Index = Frame.Frame & ~0x10000000;
            if (!BPStack || !BPStack->GetCurrentScriptStack().IsValidIndex(Index)
                || BPStack->GetCurrentScriptStack()[Index]->Node != Frame.Function) return -1;
        }
#else
        if ((Frame.Frame & 0x10000000) != 0) return -1;
#endif
        return Frame.Frame;
    }
                                                                                            
	// Resolve the debugger frame number to either a script frame number or a blueprint frame number
	TArray<int, TInlineAllocator<32>> ResolvedFrames;

	auto* Context = (asCContext*)asGetActiveContext();
	if (Context != nullptr)
	{
		int32 StackSize = Context->GetCallstackSize();

#if DO_BLUEPRINT_GUARD
		auto* BPStack = FBlueprintContextTracker::TryGet();
		int BPStackIndex = 0;
#endif

		for (int32 i = StackSize-1; i >= 0; --i)
		{
			auto* ScriptFunction = (asCScriptFunction*)Context->GetFunction(i);
			FAngelscriptCallFrame Frame;

#if DO_BLUEPRINT_GUARD
			// Append any blueprint stack frames if we have them
			int BPFrame = Context->GetBlueprintCallstackFrame(i);
			for (; BPStackIndex < BPFrame; ++BPStackIndex)
			{
				if (BPStack == nullptr)
					continue;

				auto StackView = BPStack->GetCurrentScriptStack();
				if (!StackView.IsValidIndex(BPStackIndex))
					continue;

				UFunction* Function = StackView[BPStackIndex]->Node;
                                                                                                                                
#if 0
                                                                                                                              
				if (Function == nullptr || Function->HasAnyFunctionFlags(FUNC_RuntimeGenerated))
                                                                                                                           
#endif
				if (Function == nullptr
					|| IsAngelscriptRuntimeGeneratedFunction(Function))
                                                                                                                         
					continue;
				if (Function->HasAnyFunctionFlags(FUNC_UbergraphFunction) && BPStackIndex > 0)
					continue;

				ResolvedFrames.Insert(FLAG_BlueprintFrame | BPStackIndex, 0);
			}
#endif

			// Append the script stack frame
			if (ScriptFunction != nullptr)
			{
				if (ScriptFunction->GetFuncType() == asEFuncType::asFUNC_SYSTEM)
				{
					FString FunctionName = ANSI_TO_TCHAR(ScriptFunction->GetName());
					if (FunctionName.StartsWith(TEXT("__")))
						continue;
				}
                                                                                                     
				if (ScriptFunction->traits.GetTrait(asTRAIT_GENERATED_FUNCTION) && !ScriptFunction->userMappedGeneratedFunction)
                                                                                                   
				{
					continue;
				}
				ResolvedFrames.Insert(i, 0);
			}
		}
	}

	if (ResolvedFrames.IsValidIndex(DebuggerFrame))
		return ResolvedFrames[DebuggerFrame];
	else
		return 0;
}

bool FAngelscriptDebugServer::GetDebuggerValue(const FString& Path, FDebuggerValue& CurrentValue, int32* InOutFrame, TArray<FDebuggerValue>* OutInnerValues)
{
	TGuardValue<bool> ScopeEvaluateWatch(bIsEvaluatingDebuggerWatch, true);
	StackFrameThis.Reset();

	int32 Frame = 0;
	if (InOutFrame != nullptr)
		Frame = *InOutFrame;

	FString NamePath = Path;

	int32 ColonIndex;
	if (Path.FindChar(':', ColonIndex))
	{
		if (!Path.IsValidIndex(ColonIndex+1) || Path[ColonIndex+1] != ':')
		{
			LexFromString(Frame, *Path.Left(ColonIndex));
			NamePath = Path.RightChop(ColonIndex+1);
		}
	}

                                                                                              
    const int RequestedDebuggerFrame = Frame;
                                                                                            
	Frame = ResolveDebuggerFrame(Frame);
                                                                                              
    if (auto* Read = AngelscriptCoreExtensionPoints::Private::CurrentDebugRead())
    {
        FSocket* Client = nullptr;
        for (const auto& Session : DebugSessions)
            if (Session.Value == Read->View.SessionId) { Client = Session.Key; break; }
        if (!AuthorizeFrame(Client, static_cast<EDebugMessageType>(Read->View.Operation), Frame)) return false;
    }
                                                                                            


	TArray<FExprElem> Expr;
	ParseExpression(Expr, NamePath);

	if (InOutFrame != nullptr)
		*InOutFrame = Frame;

	if (Expr.Num() == 0)
		return false;

	bool bHasPrefix = false;
	bool bPrefixLocal = false;
	bool bPrefixThis = false;
	bool bPrefixModule = false;

	// Prefixes are parsed from the front of the names list
	if (Expr[0].Name == TEXT("%local%"))
	{
		bHasPrefix = true;
		bPrefixLocal = true;
	}
	else if (Expr[0].Name == TEXT("%this%"))
	{
		bHasPrefix = true;
		bPrefixThis = true;
	}
	else if (Expr[0].Name == TEXT("%module%"))
	{
		bHasPrefix = true;
		bPrefixModule = true;
	}

	if (bHasPrefix)
	{
		if (Expr.Num() == 1)
		{
			// This is a scope lookup, so create a dummy value that we can
			// lookup later.
			CurrentValue.Name = Expr[0].Name;
			CurrentValue.bHasMembers = true;
			return true;
		}

		if (bHasPrefix)
			Expr.RemoveAt(0);
	}

	auto* Context = (asCContext*)asGetActiveContext();
	bool bValidValue = false;

	if ((Frame & FLAG_BlueprintFrame) != 0)
	{
#if DO_BLUEPRINT_GUARD
		// If this is a blueprint stack frame, we only support evaluating the 'this' pointer
		int BPFrame = Frame & ~FLAG_BlueprintFrame;
		auto* BPStack = FBlueprintContextTracker::TryGet();

		if ((!bHasPrefix || bPrefixThis) && BPStack != nullptr && BPStack->GetCurrentScriptStack().IsValidIndex(BPFrame))
		{
			UObject* StackFrameObject = BPStack->GetCurrentScriptStack()[BPFrame]->Object;
			if (StackFrameObject != nullptr)
			{
				StackFrameThis.Add(StackFrameObject);
				void* Address = &StackFrameThis.Last();

				auto Usage = FAngelscriptTypeUsage::FromClass(UASClass::GetFirstASOrNativeClass(StackFrameObject->GetClass()));
				if (Expr[0].Name == TEXT("this"))
				{
					if (Usage.GetDebuggerValue(Address, CurrentValue))
						bValidValue = true;
				}
				else
				{
					if (Usage.GetDebuggerMember(Address, Expr[0].Name, CurrentValue))
						bValidValue = true;
				}
			}
		}
#endif
	}
	else
	{
		auto AnsiStartVar = StringCast<ANSICHAR>(*Expr[0].Name);

		// First lookup is special, it goes through scope detection
		// * Local variable Scope
		if (Context != nullptr && Frame < (int32)Context->GetCallstackSize() && (!bHasPrefix || bPrefixLocal))
		{
			int32 VarCount = Context->GetVarCount(Frame);
			for (int32 i = 0; i < VarCount; ++i)
			{
				if (!Context->IsVarInScope(i, Frame))
					continue;

				const char* VarName = Context->GetVarName(i, Frame);
				if (FCStringAnsi::Strcmp(VarName, AnsiStartVar.Get()) == 0)
				{
					auto Usage = FAngelscriptTypeUsage::FromTypeId(Context->GetVarTypeId(i, Frame));
					if (auto* VarAddress = Context->GetAddressOfVar(i, Frame))
					{
						if (Usage.GetDebuggerValue(VarAddress, CurrentValue))
						{
							bValidValue = true;
							break;
						}
					}
				}
			}
		}

		// * this Scope
		if (!bValidValue && Context != nullptr && Frame < (int32)Context->GetCallstackSize() && (!bHasPrefix || bPrefixThis))
		{
			int32 ThisTypeId = Context->GetThisTypeId(Frame);
			StackFrameThis.Add(ThisTypeId != 0 ? Context->GetThisPointer(Frame) : nullptr);
			if (StackFrameThis.Last() != nullptr)
			{
				auto Usage = FAngelscriptTypeUsage::FromTypeId(ThisTypeId);

				bool bIsHandle = true;
				if (Usage.ScriptType != nullptr && (Usage.ScriptType->GetFlags() & asOBJ_VALUE) != 0)
					bIsHandle = false;

				void* Address = bIsHandle ? &StackFrameThis.Last() : StackFrameThis.Last();

				if (Expr[0].Name == TEXT("this"))
				{
					if (Usage.GetDebuggerValue(Address, CurrentValue))
						bValidValue = true;
				}
				else
				{
					if (Usage.GetDebuggerMember(Address, Expr[0].Name, CurrentValue))
						bValidValue = true;
				}
			}
		}

		// * Module Scope
		if (!bValidValue && Context != nullptr && Frame < (int32)Context->GetCallstackSize() && (!bHasPrefix || bPrefixModule))
		{
			auto* Function = Context->GetFunction(Frame);
			auto* Module = Function != nullptr ? Function->GetModule() : nullptr;
			if (Module != nullptr)
			{
				int32 VarCount = Module->GetGlobalVarCount();
				for (int32 i = 0; i < VarCount; ++i)
				{
					const char* VarName;
					int32 TypeId;
					Module->GetGlobalVar(i, &VarName, nullptr, &TypeId);

					if (FCStringAnsi::Strcmp(VarName, AnsiStartVar.Get()) == 0)
					{
						auto Usage = FAngelscriptTypeUsage::FromTypeId(TypeId);

						if (Usage.GetDebuggerValue(Module->GetAddressOfGlobalVar(i), CurrentValue))
						{
							bValidValue = true;
							break;
						}
					}
				}
			}
		}
	}

	// * Global Scope
	if (!bValidValue && Context != nullptr)
	{
                                                                                              
        if (auto* Read = AngelscriptCoreExtensionPoints::Private::CurrentDebugRead())
        {
            auto View = Read->View;
            View.Scope = AngelscriptCoreExtensionPoints::EDebugAccessScope::Global;
            View.ModuleGenerationId = {};
            View.SourceIdentity.Reset();
            if (!AngelscriptCoreExtensionPoints::Private::AllowDebugRead(View)) return false;
        }
                                                                                            

		auto* Engine = Context->m_engine;
		asSNameSpace* ns = Engine->defaultNamespace;

		FString VariableName = Expr[0].Name;
		FString NamespaceName;

		int32 SepIndex = -1;
		if (Expr[0].Name.FindLastChar(':', SepIndex))
		{
			if (SepIndex > 0 && Expr[0].Name[SepIndex-1] == ':')
			{
				VariableName = Expr[0].Name.Mid(SepIndex+1);
				NamespaceName = Expr[0].Name.Mid(0, SepIndex-1);

				ns = Engine->FindNameSpace(TCHAR_TO_ANSI(*NamespaceName));
			}
		}

		if (ns != nullptr)
		{
			auto AnsiVariableName = StringCast<ANSICHAR>(*VariableName);

			// Is it a registered global variable?
			asCGlobalProperty* GlobalProperty = Engine->registeredGlobalPropTable.FindFirst(AnsiVariableName.Get(), ns);

			// Is it a script global variable?
			if (GlobalProperty == nullptr)
			{
				GlobalProperty = Engine->allScriptGlobalVariables.FindFirst(AnsiVariableName.Get(), ns);
			}

			if (GlobalProperty != nullptr)
			{
                                                                                              
                if (!AngelscriptCoreExtensionPoints::Private::AllowDebugModule(GlobalProperty->module)) return false;
                                                                                            

				auto Usage = FAngelscriptTypeUsage::FromDataType(GlobalProperty->type);

				auto* GlobalAddress = GlobalProperty->GetAddressOfValue();
				if (GlobalAddress != nullptr)
				{
					// Value types are still stored as a pointer inside the global variable and allocated on the heap
					if (GlobalProperty->type.IsObject() && !GlobalProperty->type.IsObjectHandle())
						GlobalAddress = *(void**)GlobalAddress;

					if (GlobalAddress != nullptr && Usage.GetDebuggerValue(GlobalAddress, CurrentValue))
					{
						bValidValue = true;
					}
				}
			}

			// Is it a registered global property accessor?
			if (!bValidValue)
			{
				auto AnsiGetterName = StringCast<ANSICHAR>(*(TEXT("Get") + VariableName));
				asCScriptFunction* GlobalFunction = Engine->registeredGlobalFuncTable.FindFirst(AnsiGetterName.Get(), ns);

				// Is it a script global property accessor?
				if (GlobalFunction == nullptr)
				{
					GlobalFunction = Engine->allScriptGlobalFunctions.FindFirst(AnsiGetterName.Get(), ns);
				}

				if (GlobalFunction != nullptr)
				{
					if (FAngelscriptType::GetDebuggerValueFromFunction(GlobalFunction, nullptr, CurrentValue))
					{
						bValidValue = true;
					}
				}
			}
		}

		// See if it's an enum
		if (!bValidValue)
		{
			if (!NamespaceName.IsEmpty() && !VariableName.IsEmpty())
			{
				auto* EnumType = CastToEnumType((asCTypeInfo*)Engine->GetTypeInfoByName(TCHAR_TO_ANSI(*NamespaceName)));
				if (EnumType != nullptr)
				{
                                                                                              
                    if (!AngelscriptCoreExtensionPoints::Private::AllowDebugType(EnumType)) return false;
                                                                                            

					for (int i = 0, Count = EnumType->enumValues.GetLength(); i < Count; ++i)
					{
						if (EnumType->enumValues[i]->name == TCHAR_TO_ANSI(*VariableName))
						{
							CurrentValue.Name = Expr[0].Name;
							CurrentValue.Type = NamespaceName;
							CurrentValue.Value = FString::Printf(TEXT("%d"), EnumType->enumValues[i]->value);
							bValidValue = true;
							break;
						}
					}
				}
			}
		}
	}

	// No value was found in scope, nothing to show
	if (!bValidValue)
		return false;

	// Subsequent lookups are done from the existing debug value
	TArray<FDebuggerValue> ValueStack;
	ValueStack.Add(MoveTemp(CurrentValue));

	for (int32 i = 1, Count = Expr.Num(); i < Count; ++i)
	{
		const FDebuggerValue& TopValue = ValueStack.Last();
		if (!TopValue.bHasMembers)
		{
			bValidValue = false;
			break;
		}

		FString MemberName = Expr[i].Name;
		if (Expr[i].bIsSubscript)
		{
			// Subscripts should resolve as values to become members if possible
			FDebuggerValue InnerValue;
			int32 InnerFrame = Frame;
                                                                                              
            if (AngelscriptCoreExtensionPoints::Private::CurrentDebugRead()) InnerFrame = RequestedDebuggerFrame;
                                                                                            

			if (GetDebuggerValue(MemberName, InnerValue, &InnerFrame))
				MemberName = InnerValue.Value;

			MemberName = TEXT("[") + MemberName + TEXT("]");
		}

		FDebuggerValue NewValue;
		if (TopValue.Usage.GetDebuggerMember(TopValue.Address, MemberName, NewValue))
		{
			ValueStack.Add(MoveTemp(NewValue));
		}
		else
		{
			bValidValue = false;
			break;
		}
	}

	CurrentValue = MoveTemp(ValueStack.Last());
	ValueStack.Pop();

	if (OutInnerValues != nullptr)
	{
		*OutInnerValues = MoveTemp(ValueStack);
		return bValidValue;
	}
	else
	{
		CurrentValue.Address = nullptr;
		CurrentValue.ClearLiteral();
		return bValidValue;
	}
}

bool FAngelscriptDebugServer::GetDebuggerScope(const FString& Path, FDebuggerScope& Scope)
{
	TGuardValue<bool> ScopeEvaluateWatch(bIsEvaluatingDebuggerWatch, true);
	StackFrameThis.Reset();

	int32 Frame;
	FDebuggerValue CurrentValue;
	TArray<FDebuggerValue> InnerValues;
	if (!GetDebuggerValue(Path, CurrentValue, &Frame, &InnerValues))
		return false;

	// Values without members aren't a scope
	if (!CurrentValue.bHasMembers)
		return false;

	auto* Context = asGetActiveContext();

	if ((Frame & FLAG_BlueprintFrame) != 0)
	{
#if DO_BLUEPRINT_GUARD
		// If this is a blueprint stack frame, we only support evaluating the 'this' pointer
		if (CurrentValue.Name == TEXT("%this%"))
		{
			int BPFrame = Frame & ~FLAG_BlueprintFrame;
			auto* BPStack = FBlueprintContextTracker::TryGet();

			if (BPStack != nullptr && BPStack->GetCurrentScriptStack().IsValidIndex(BPFrame))
			{
				UObject* StackFrameObject = BPStack->GetCurrentScriptStack()[BPFrame]->Object;
				if (StackFrameObject != nullptr)
				{
					StackFrameThis.Add(StackFrameObject);

					auto Usage = FAngelscriptTypeUsage::FromClass(UASClass::GetFirstASOrNativeClass(StackFrameObject->GetClass()));
					return Usage.GetDebuggerScope(&StackFrameThis.Last(), Scope);
				}
			}
		}
#endif
	}
	else
	{
		// Special scopes are implemented here
		// * Local variable Scope
		if (CurrentValue.Name == TEXT("%local%"))
		{
			if (Context != nullptr && Frame < (int32)Context->GetCallstackSize())
			{
				int32 VarCount = Context->GetVarCount(Frame);
				for (int32 i = 0; i < VarCount; ++i)
				{
					if (!Context->IsVarInScope(i, Frame))
						continue;

					const char* VarName = Context->GetVarName(i, Frame);
					auto Usage = FAngelscriptTypeUsage::FromTypeId(Context->GetVarTypeId(i, Frame));

					FDebuggerValue VarValue;
					if (void* VarAddress = Context->GetAddressOfVar(i, Frame))
					{
						if (Usage.GetDebuggerValue(VarAddress, VarValue))
						{
							VarValue.Name = ANSI_TO_TCHAR(VarName);
							Scope.Values.Add(MoveTemp(VarValue));
						}
					}
				}
			}

			return true;
		}

		// * this Scope
		if (CurrentValue.Name == TEXT("%this%"))
		{
			if (Context != nullptr && Frame < (int32)Context->GetCallstackSize())
			{
				int32 ThisTypeId = Context->GetThisTypeId(Frame);
				void* ThisPtr = ThisTypeId != 0 ? Context->GetThisPointer(Frame) : nullptr;
				if (ThisPtr != nullptr)
				{
					auto Usage = FAngelscriptTypeUsage::FromTypeId(ThisTypeId);

					bool bIsHandle = true;
					if (Usage.ScriptType != nullptr && (Usage.ScriptType->GetFlags() & asOBJ_VALUE) != 0)
						bIsHandle = false;

					void* Address = bIsHandle ? &ThisPtr : ThisPtr;
					return Usage.GetDebuggerScope(Address, Scope);
				}
			}

			return false;
		}

		// * Module Scope
		if (CurrentValue.Name == TEXT("%module%"))
		{
			if (Context != nullptr && Frame < (int32)Context->GetCallstackSize())
			{
				auto* Function = Context->GetFunction(Frame);
				auto* Module = Function != nullptr ? Function->GetModule() : nullptr;
				if (Module != nullptr)
				{
					int32 VarCount = Module->GetGlobalVarCount();
					for (int32 i = 0; i < VarCount; ++i)
					{
						const char* VarName;
						int32 TypeId;
						Module->GetGlobalVar(i, &VarName, nullptr, &TypeId);
						auto Usage = FAngelscriptTypeUsage::FromTypeId(TypeId);

						FDebuggerValue VarValue;
						if (Usage.GetDebuggerValue(Module->GetAddressOfGlobalVar(i), VarValue))
						{
							VarValue.Name = ANSI_TO_TCHAR(VarName);
							if (!VarValue.Name.StartsWith(TEXT("__")))
							{
								Scope.Values.Add(MoveTemp(VarValue));
							}
						}
					}
				}
			}

			return true;
		}
	}

	// This was a regular variable scope, so perform its lookup
	const int32 CurrentScopeCount = Scope.Values.Num();
	bool bSuccess = CurrentValue.Usage.GetDebuggerScope(CurrentValue.Address, Scope);
	const int32 AddedScopeValues = Scope.Values.Num() - CurrentScopeCount;

	// If our current value is a temporary, make sure we fetch the scope from the "real" address and propagate those child property addresses too
	if (CurrentValue.bTemporaryValue)
	{
		FDebuggerScope MonitorableScope;
		if (CurrentValue.NonTemporaryAddress != nullptr)
			CurrentValue.Usage.GetDebuggerScope(CurrentValue.NonTemporaryAddress, MonitorableScope);

		for (int i = 0; i < AddedScopeValues; i++)
		{
			auto& Value = Scope.Values[Scope.Values.Num() - AddedScopeValues + i];
			if (i < MonitorableScope.Values.Num())
				Value.NonTemporaryAddress = MonitorableScope.Values[i].GetNonTemporaryAddress();
			Value.bTemporaryValue = CurrentValue.bTemporaryValue;
		}
	}

	return bSuccess;
}

void FAngelscriptDebugServer::TrySendingMessages(FSocket* Client)
{
	TArray<FQueuedMessage>& Queue = QueuedSends.FindOrAdd(Client);
	while (Queue.Num() != 0)
	{
		FQueuedMessage& Msg = Queue[0];
                                                                                              
        if (Msg.Access)
        {
            auto& Access = AngelscriptCoreExtensionPoints::Private::DebugAccess();
            bool bValid = !bDrainingDebugAccess && Msg.Access->Session == DebugSessions.FindRef(Client)
                && Msg.Access->Epoch == Access.Epoch;
            if (bValid)
                for (const auto& Read : Msg.Access->Reads)
                    if (!IsDebugIdentityLive(Read) || !Access.Allow(Read)) { bValid = false; break; }
            if (!bValid) { Client->Close(); Queue.Empty(); return; }
        }
                                                                                            

		if (Msg.FirstTry < 0)
			Msg.FirstTry = FPlatformTime::Seconds();

		int32 BytesSent;
		if (!Client->Send(Msg.Buffer.GetData(), Msg.Buffer.Num(), BytesSent))
			break;

                                                                                              
        if (Msg.Access && BytesSent < Msg.Buffer.Num())
        {
            if (BytesSent > 0) Msg.Buffer.RemoveAt(0, BytesSent);
            break;
        }
                                                                                            
		Queue.RemoveAt(0);
	}
}

                                                                                              
using namespace AngelscriptCoreExtensionPoints;
namespace
{
static_assert(static_cast<uint8>(EDebugMessageType::Diagnostics) == static_cast<uint8>(EDebugAccessOperation::Diagnostics));
static_assert(static_cast<uint8>(EDebugMessageType::RequestDebugDatabase) == static_cast<uint8>(EDebugAccessOperation::RequestDebugDatabase));
static_assert(static_cast<uint8>(EDebugMessageType::DebugDatabase) == static_cast<uint8>(EDebugAccessOperation::DebugDatabase));
static_assert(static_cast<uint8>(EDebugMessageType::StartDebugging) == static_cast<uint8>(EDebugAccessOperation::StartDebugging));
static_assert(static_cast<uint8>(EDebugMessageType::StopDebugging) == static_cast<uint8>(EDebugAccessOperation::StopDebugging));
static_assert(static_cast<uint8>(EDebugMessageType::Pause) == static_cast<uint8>(EDebugAccessOperation::Pause));
static_assert(static_cast<uint8>(EDebugMessageType::Continue) == static_cast<uint8>(EDebugAccessOperation::Continue));
static_assert(static_cast<uint8>(EDebugMessageType::RequestCallStack) == static_cast<uint8>(EDebugAccessOperation::RequestCallStack));
static_assert(static_cast<uint8>(EDebugMessageType::CallStack) == static_cast<uint8>(EDebugAccessOperation::CallStack));
static_assert(static_cast<uint8>(EDebugMessageType::ClearBreakpoints) == static_cast<uint8>(EDebugAccessOperation::ClearBreakpoints));
static_assert(static_cast<uint8>(EDebugMessageType::SetBreakpoint) == static_cast<uint8>(EDebugAccessOperation::SetBreakpoint));
static_assert(static_cast<uint8>(EDebugMessageType::HasStopped) == static_cast<uint8>(EDebugAccessOperation::HasStopped));
static_assert(static_cast<uint8>(EDebugMessageType::HasContinued) == static_cast<uint8>(EDebugAccessOperation::HasContinued));
static_assert(static_cast<uint8>(EDebugMessageType::StepOver) == static_cast<uint8>(EDebugAccessOperation::StepOver));
static_assert(static_cast<uint8>(EDebugMessageType::StepIn) == static_cast<uint8>(EDebugAccessOperation::StepIn));
static_assert(static_cast<uint8>(EDebugMessageType::StepOut) == static_cast<uint8>(EDebugAccessOperation::StepOut));
static_assert(static_cast<uint8>(EDebugMessageType::EngineBreak) == static_cast<uint8>(EDebugAccessOperation::EngineBreak));
static_assert(static_cast<uint8>(EDebugMessageType::RequestVariables) == static_cast<uint8>(EDebugAccessOperation::RequestVariables));
static_assert(static_cast<uint8>(EDebugMessageType::Variables) == static_cast<uint8>(EDebugAccessOperation::Variables));
static_assert(static_cast<uint8>(EDebugMessageType::RequestEvaluate) == static_cast<uint8>(EDebugAccessOperation::RequestEvaluate));
static_assert(static_cast<uint8>(EDebugMessageType::Evaluate) == static_cast<uint8>(EDebugAccessOperation::Evaluate));
static_assert(static_cast<uint8>(EDebugMessageType::GoToDefinition) == static_cast<uint8>(EDebugAccessOperation::GoToDefinition));
static_assert(static_cast<uint8>(EDebugMessageType::BreakOptions) == static_cast<uint8>(EDebugAccessOperation::BreakOptions));
static_assert(static_cast<uint8>(EDebugMessageType::RequestBreakFilters) == static_cast<uint8>(EDebugAccessOperation::RequestBreakFilters));
static_assert(static_cast<uint8>(EDebugMessageType::BreakFilters) == static_cast<uint8>(EDebugAccessOperation::BreakFilters));
static_assert(static_cast<uint8>(EDebugMessageType::Disconnect) == static_cast<uint8>(EDebugAccessOperation::Disconnect));
static_assert(static_cast<uint8>(EDebugMessageType::DebugDatabaseFinished) == static_cast<uint8>(EDebugAccessOperation::DebugDatabaseFinished));
static_assert(static_cast<uint8>(EDebugMessageType::AssetDatabaseInit) == static_cast<uint8>(EDebugAccessOperation::AssetDatabaseInit));
static_assert(static_cast<uint8>(EDebugMessageType::AssetDatabase) == static_cast<uint8>(EDebugAccessOperation::AssetDatabase));
static_assert(static_cast<uint8>(EDebugMessageType::AssetDatabaseFinished) == static_cast<uint8>(EDebugAccessOperation::AssetDatabaseFinished));
static_assert(static_cast<uint8>(EDebugMessageType::FindAssets) == static_cast<uint8>(EDebugAccessOperation::FindAssets));
static_assert(static_cast<uint8>(EDebugMessageType::DebugDatabaseSettings) == static_cast<uint8>(EDebugAccessOperation::DebugDatabaseSettings));
static_assert(static_cast<uint8>(EDebugMessageType::PingAlive) == static_cast<uint8>(EDebugAccessOperation::PingAlive));
static_assert(static_cast<uint8>(EDebugMessageType::DebugServerVersion) == static_cast<uint8>(EDebugAccessOperation::DebugServerVersion));
static_assert(static_cast<uint8>(EDebugMessageType::CreateBlueprint) == static_cast<uint8>(EDebugAccessOperation::CreateBlueprint));
static_assert(static_cast<uint8>(EDebugMessageType::ReplaceAssetDefinition) == static_cast<uint8>(EDebugAccessOperation::ReplaceAssetDefinition));
static_assert(static_cast<uint8>(EDebugMessageType::SetDataBreakpoints) == static_cast<uint8>(EDebugAccessOperation::SetDataBreakpoints));
static_assert(static_cast<uint8>(EDebugMessageType::ClearDataBreakpoints) == static_cast<uint8>(EDebugAccessOperation::ClearDataBreakpoints));
static_assert(static_cast<uint8>(EDebugMessageType::StopPIE) == static_cast<uint8>(EDebugAccessOperation::StopPIE));
EDebugAccessOperation DebugOperation(EDebugMessageType Message)
{
    return static_cast<uint8>(Message) <= static_cast<uint8>(EDebugMessageType::StopPIE)
        ? static_cast<EDebugAccessOperation>(Message) : EDebugAccessOperation::Count;
}
}
FDebugAccessView FAngelscriptDebugServer::DebugView(FSocket* Client,
    EDebugMessageType MessageType, EDebugAccessPhase Phase) const
{
    FDebugAccessView View;
    View.Operation = DebugOperation(MessageType);
    View.Phase = Phase;
    View.SessionId = DebugSessions.FindRef(Client);
    View.Scope = EDebugAccessScope::Global;
    return View;
}
bool FAngelscriptDebugServer::IsDebugIdentityLive(const FDebugAccessView& View) const
{
    if (View.Scope == EDebugAccessScope::Unknown) return false;
    if (View.Scope != EDebugAccessScope::Script) return true;
    if (!IsInGameThread()) return false;
    auto Module = FAngelscriptManager::Get().GetModule(View.ModuleGenerationId.ModuleName);
    return Module.IsValid() && Private::GetModuleGeneration(static_cast<asCModule*>(Module->ScriptModule))
        == View.ModuleGenerationId.Generation;
}
bool FAngelscriptDebugServer::AuthorizePublish(FSocket* Client, EDebugMessageType MessageType,
    TArray<FDebugAccessView>& Reads)
{
    if (!Private::DebugAccess().Enabled.load(std::memory_order_acquire)) return true;
    if (!IsInGameThread() || bDrainingDebugAccess) return false;
    FDebugAccessView View = DebugView(Client, MessageType, EDebugAccessPhase::Publish);
    if (auto* Read = Private::CurrentDebugRead())
    {
        if (Read->View.SessionId != View.SessionId) return false;
        View.Scope = Read->View.Scope;
        View.ModuleGenerationId = Read->View.ModuleGenerationId;
        View.SourceIdentity = Read->View.SourceIdentity;
        Reads = Read->Reads;
    }
    else if (MessageType == EDebugMessageType::HasStopped || MessageType == EDebugMessageType::HasContinued)
    {
        auto* Context = asGetActiveContext();
        View = Private::DebugFunctionView(Context ? Context->GetFunction(0) : nullptr, View);
        if (DebugStopFunction)
        {
            auto Exception = Private::DebugFunctionView(DebugStopFunction, View);
            if (!IsDebugIdentityLive(Exception) || !Private::DebugAccess().Allow(Exception)) return false;
            Reads.Add(Exception);
        }
    }
    else if (MessageType == EDebugMessageType::AssetDatabase || MessageType == EDebugMessageType::AssetDatabaseInit
        || MessageType == EDebugMessageType::AssetDatabaseFinished)
    {
        auto Native = View;
        Native.Scope = EDebugAccessScope::Native;
        if (!Private::DebugAccess().Allow(Native)) return false;
        Reads.Add(Native);
    }
    else if (MessageType != EDebugMessageType::PingAlive && MessageType != EDebugMessageType::DebugServerVersion)
        View.Scope = EDebugAccessScope::Unknown;
    TArray<FDebugAccessView> Proofs;
    auto Require = [&](const FDebugAccessView& Check)
    {
        if (Check.SessionId != View.SessionId) return false;
        if (Proofs.ContainsByPredicate([&](const FDebugAccessView& Existing)
            { return Existing.Operation == Check.Operation && Existing.Phase == Check.Phase && Existing.SessionId == Check.SessionId
                && Existing.Scope == Check.Scope && Existing.ModuleGenerationId.Generation == Check.ModuleGenerationId.Generation
                && Existing.ModuleGenerationId.ModuleName == Check.ModuleGenerationId.ModuleName && Existing.SourceIdentity == Check.SourceIdentity; })) return true;
        if (!IsDebugIdentityLive(Check) || !Private::DebugAccess().Allow(Check)) return false;
        Proofs.Add(Check);
        return true;
    };
    for (const auto& Dependency : Reads)
    {
        if (!Require(Dependency)) return false;
        auto Read = Dependency;
        Read.Operation = View.Operation;
        Read.Phase = EDebugAccessPhase::Read;
        if (!Require(Read)) return false;
        Read.Phase = EDebugAccessPhase::Publish;
        if (!Require(Read)) return false;
    }
    auto Read = View;
    Read.Phase = EDebugAccessPhase::Read;
    if (!Require(Read) || !Require(View)) return false;
    Reads = MoveTemp(Proofs);
    return true;
}
bool FAngelscriptDebugServer::AuthorizeFrame(FSocket* Client, EDebugMessageType MessageType, int Frame)
{
    if (!Private::DebugAccess().Enabled.load(std::memory_order_acquire)) return true;
    auto* Context = asGetActiveContext();
    auto View = DebugView(Client, MessageType, EDebugAccessPhase::Read);
    if (Frame < 0) return false;
    if ((Frame & FLAG_BlueprintFrame) != 0) View.Scope = EDebugAccessScope::Native;
    else View = Private::DebugFunctionView(Context && Frame < int(Context->GetCallstackSize())
        ? Context->GetFunction(Frame) : nullptr, View);
    if (!IsDebugIdentityLive(View) || !Private::AllowDebugRead(View)) return false;
    if (auto* Read = Private::CurrentDebugRead()) Read->View = View;
    return true;
}
void FAngelscriptDebugServer::DrainDebugAccess()
{
    bDrainingDebugAccess = true;
    if (Listener) Listener->Stop();
    auto& Access = Private::DebugAccess();
    {
        FScopeLock Lock(&Access.Mutex);
        Access.bClosing = true;
    }
    for (;;)
    {
        { FScopeLock Lock(&Access.Mutex); if (!Access.Calls && !Access.Readers) break; }
        FPlatformProcess::Sleep(0);
    }
    bIsPaused = false;
    bIsDebugging = false;
    ClearAllBreakpoints();
    ClearAllDataBreakpoints();
    FSocket* Pending = nullptr;
    while (PendingClients.Dequeue(Pending)) { Pending->Close(); }
    for (FSocket* Client : Clients) Client->Close();
    QueuedSends.Empty();
    DebugFrames.Empty();
    DebugSessions.Empty();
    DebugInputs.Empty();
    CallstackRequests.Empty();
    ClientsThatAreDebugging.Empty();
    ClientsThatWantDebugDatabase.Empty();
    Clients.Empty();
    if (bAssetRegistryBound && FModuleManager::Get().IsModuleLoaded(TEXT("AssetRegistry")))
    {
        auto& Registry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
        Registry.OnAssetAdded().Remove(AssetAddedHandle);
        Registry.OnAssetRemoved().Remove(AssetRemovedHandle);
        Registry.OnAssetRenamed().Remove(AssetRenamedHandle);
        Registry.OnFilesLoaded().Remove(AssetsLoadedHandle);
    }
}
                                                                                            

                                                                                              
bool FAngelscriptDebugServer::HasDebugStopReaders(asIScriptFunction* Function)
{
    if (!AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire)) return true;
    if (!IsInGameThread() || bDrainingDebugAccess) return false;
    DebugPauseSessions.Reset();
    for (FSocket* Client : ClientsThatAreDebugging)
    {
        auto View = AngelscriptCoreExtensionPoints::Private::DebugFunctionView(Function,
            DebugView(Client, EDebugMessageType::HasStopped, AngelscriptCoreExtensionPoints::EDebugAccessPhase::Read));
        if (!IsDebugIdentityLive(View) || !AngelscriptCoreExtensionPoints::Private::DebugAccess().Allow(View)) continue;
        if (DebugStopFunction)
        {
            auto Exception = AngelscriptCoreExtensionPoints::Private::DebugFunctionView(DebugStopFunction, View);
            if (!IsDebugIdentityLive(Exception) || !AngelscriptCoreExtensionPoints::Private::DebugAccess().Allow(Exception)) continue;
        }
        DebugPauseSessions.Add(View.SessionId);
    }
    return !DebugPauseSessions.IsEmpty();
}
bool FAngelscriptDebugServer::HasDebugAssetReaders()
{
    if (!AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire)) return true;
    if (!IsInGameThread() || bDrainingDebugAccess) return false;
    for (FSocket* Client : ClientsThatWantDebugDatabase)
    {
        auto View = DebugView(Client, EDebugMessageType::AssetDatabase, AngelscriptCoreExtensionPoints::EDebugAccessPhase::Read);
        if (!AngelscriptCoreExtensionPoints::Private::DebugAccess().Allow(View)) continue;
        View.Scope = AngelscriptCoreExtensionPoints::EDebugAccessScope::Native;
        if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Allow(View)) return true;
    }
    return false;
}
                                                                                            

                                                                                              
void FAngelscriptDebugServer::ClearDebugSessionBreakpoints(FSocket* Client, const FString* OnlyKey)
{
    const uint64 Session = DebugSessions.FindRef(Client);
    auto* Owned = DebugSessionBreakpoints.Find(Session);
    if (!Owned) return;
    for (auto It = Owned->CreateIterator(); It; ++It)
    {
        if (OnlyKey && It.Key() != *OnlyKey) continue;
        auto* Active = Breakpoints.Find(It.Key());
        if (Active && Active->IsValid())
        {
            for (int32 Line : It.Value())
            {
                bool bOtherOwner = false;
                for (const auto& Other : DebugSessionBreakpoints)
                    if (Other.Key != Session)
                        if (const auto* Lines = Other.Value.Find(It.Key()))
                            if (Lines->Contains(Line)) { bOtherOwner = true; break; }
                if (!bOtherOwner) BreakpointCount -= (*Active)->Lines.Remove(Line);
            }
            if ((*Active)->Lines.IsEmpty() && (*Active)->Module.IsValid())
                if (auto* Module = static_cast<asCModule*>((*Active)->Module->ScriptModule)) Module->hasBreakPoints = false;
        }
        if (auto* Views = DebugBreakpointViews.Find(Session)) Views->Remove(It.Key());
        It.RemoveCurrent();
    }
    if (Owned->IsEmpty())
    {
        DebugSessionBreakpoints.Remove(Session);
        DebugBreakpointViews.Remove(Session);
    }
}
                                                                                            

                                                                                              
FAngelscriptDebugServer::EDebugInputResult FAngelscriptDebugServer::ConsumeDebugInput(TArray<uint8>& Input, FArrayReaderPtr& Datagram)
{
    Datagram.Reset();
    if (Input.Num() < int(sizeof(int32))) return EDebugInputResult::Pending;
    int32 PacketSize = 0;
    FMemory::Memcpy(&PacketSize, Input.GetData(), sizeof(PacketSize));
    if (PacketSize <= 0 || PacketSize > 1024 * 1024) return EDebugInputResult::Invalid;
    const int32 Total = int32(sizeof(PacketSize)) + PacketSize;
    if (Input.Num() < Total) return EDebugInputResult::Pending;
    Datagram = MakeShareable(new FArrayReader(true));
    Datagram->Append(Input.GetData() + sizeof(PacketSize), PacketSize);
    Input.RemoveAt(0, Total);
    return EDebugInputResult::Ready;
}
bool FAngelscriptDebugServer::ProcessDebugInput(FSocket* Client)
{
    TArray<uint8>& Input = DebugInputs.FindOrAdd(Client);
    uint32 Available = 0;
    if (Client->HasPendingData(Available))
    {
        const int32 Capacity = 1024 * 1024 + int32(sizeof(int32)) - Input.Num();
        const int32 ReadSize = FMath::Min<int32>(int32(FMath::Min<uint32>(Available, 1024 * 1024)), Capacity);
        if (ReadSize > 0)
        {
            TArray<uint8> Bytes;
            Bytes.SetNumUninitialized(ReadSize);
            int32 Received = 0;
            if (!Client->Recv(Bytes.GetData(), ReadSize, Received) || Received <= 0)
            { Client->Close(); Input.Reset(); return false; }
            Input.Append(Bytes.GetData(), Received);
        }
    }
    for (;;)
    {
        FArrayReaderPtr Datagram;
        const auto Result = ConsumeDebugInput(Input, Datagram);
        if (Result == EDebugInputResult::Pending) return true;
        if (Result == EDebugInputResult::Invalid) { Client->Close(); Input.Reset(); return false; }
        EDebugMessageType MessageType;
        *Datagram << MessageType;
        HandleMessage(MessageType, Datagram, Client);
        if (Client->GetConnectionState() != SCS_Connected) { Input.Reset(); return false; }
    }
}
                                                                                            
