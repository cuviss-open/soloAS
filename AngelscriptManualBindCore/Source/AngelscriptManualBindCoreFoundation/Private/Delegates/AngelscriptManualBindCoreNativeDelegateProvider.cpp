// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreNativeDelegateProvider.h"
#include "AngelscriptManualBindCoreFoundationDelegates.h"
#include "AngelscriptOptionalProviders.h"
#include "AngelscriptManager.h"
#include "AngelscriptType.h"
#include "Containers/Ticker.h"
#include "Misc/CoreDelegates.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/GCObject.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"
#include "StartAngelscriptHeaders.h"
#include "angelscript.h"
#include "EndAngelscriptHeaders.h"

namespace AngelscriptAutoBind::Foundation
{
namespace
{
using namespace AngelscriptCoreExtensionPoints;
TMap<const asITypeInfo*, int32> NativeTypes;
FDelegateHandle ProviderHandle, PreExitHandle;
FTSTicker::FDelegateHandle StopTicker;
bool bStopping = false;
uint64 CaptureGeneration = 1;

// Every UE delegate copy owns an independent capture. The weak inventory only
// releases capture schemas at the consumer's safe reload point.
struct FNativeCapture final : FGCObject
{
    TWeakObjectPtr<UObject> Owner;
    TWeakObjectPtr<UFunction> Function;
    uint64 Generation = CaptureGeneration;
    FInstancedStruct Value;
    FNativeCapture() = default;
    FNativeCapture(const FNativeCapture& Other)
        : Owner(Other.Owner), Function(Other.Function), Generation(Other.Generation), Value(Other.Value) {}
    void AddReferencedObjects(FReferenceCollector& Collector) override { Value.AddStructReferencedObjects(Collector); }
    FString GetReferencerName() const override { return TEXT("MBC native delegate capture"); }
};
TArray<TWeakPtr<FNativeCapture, ESPMode::ThreadSafe>> Captures;
TSharedPtr<FNativeCapture, ESPMode::ThreadSafe> OwnCapture(const FNativeCapture& Source)
{
    Captures.RemoveAllSwap([](const auto& Item) { return !Item.IsValid(); });
    auto Result = MakeShared<FNativeCapture, ESPMode::ThreadSafe>(Source);
    Captures.Add(Result);
    return Result;
}
void InvalidateCaptures()
{
    ++CaptureGeneration;
    for (const auto& Weak : Captures)
        if (auto Item = Weak.Pin()) { Item->Value.Reset(); Item->Function.Reset(); }
    Captures.Reset();
}

int32 Invoke(FNativeCapture& Capture, int32 Argument)
{
    if (!IsInGameThread() || Capture.Generation != CaptureGeneration) return 0;
    auto* Owner = Capture.Owner.Get();
    auto* Function = Capture.Function.Get();
    if (!Owner || !Function) return 0;
    // A local value keeps reentrant removal of the delegate from destroying the
    // capture during ProcessEvent. Mutations are committed only to a live epoch.
    FNativeCapture Snapshot(Capture);
    FStructOnScope Parameters(Function);
    FStructProperty* CaptureProperty = nullptr;
    FIntProperty* ReturnProperty = nullptr;
    for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
    {
        if (auto* Struct = CastField<FStructProperty>(*It))
        {
            CaptureProperty = Struct;
            Struct->CopyCompleteValue(Struct->ContainerPtrToValuePtr<void>(Parameters.GetStructMemory()), Snapshot.Value.GetMemory());
        }
        else if (auto* Integer = CastField<FIntProperty>(*It))
        {
            if (Integer->HasAnyPropertyFlags(CPF_ReturnParm)) ReturnProperty = Integer;
            else Integer->SetPropertyValue_InContainer(Parameters.GetStructMemory(), Argument);
        }
    }
    Owner->ProcessEvent(Function, Parameters.GetStructMemory());
    if (CaptureProperty && Capture.Generation == CaptureGeneration)
        Capture.Value.InitializeAs(CaptureProperty->Struct, CaptureProperty->ContainerPtrToValuePtr<uint8>(Parameters.GetStructMemory()));
    return ReturnProperty ? ReturnProperty->GetPropertyValue_InContainer(Parameters.GetStructMemory()) : 0;
}

template<typename ReturnType, bool bArgument>
struct TNativeCall
{
    TSharedPtr<FNativeCapture, ESPMode::ThreadSafe> Capture;
    explicit TNativeCall(const FNativeCapture& Source) : Capture(OwnCapture(Source)) {}
    TNativeCall(const TNativeCall& Other)
        : Capture(IsInGameThread() ? OwnCapture(*Other.Capture) : Other.Capture) {}
    TNativeCall(TNativeCall&&) = default;
    ReturnType operator()() const requires (!bArgument) { auto KeepAlive = Capture; Invoke(*KeepAlive, 0); }
    ReturnType operator()(int32 Argument) const requires bArgument
    {
        auto KeepAlive = Capture;
        if constexpr (std::is_void_v<ReturnType>) Invoke(*KeepAlive, Argument);
        else return Invoke(*KeepAlive, Argument);
    }
};

// The consumer's handle is a reflected AS value. Validate fields rather than
// sharing product headers or assuming its C++ layout matches Foundation's.
bool HandleFields(asIScriptEngine* Engine, int TypeId, void* Address,
    FUInt64Property*& Lease, FUInt64Property*& Item)
{
    if (!Address) return false;
    auto* Type = Engine->GetTypeInfoById(TypeId);
    if (!Type || FCStringAnsi::Strcmp(Type->GetName(), "FScriptLambdaHandle") != 0) return false;
    const auto Usage = FAngelscriptTypeUsage::FromTypeId(TypeId);
    auto* Struct = Cast<UScriptStruct>(Usage.GetUnrealStruct());
    Lease = Struct ? FindFProperty<FUInt64Property>(Struct, TEXT("Lease")) : nullptr;
    Item = Struct ? FindFProperty<FUInt64Property>(Struct, TEXT("Item")) : nullptr;
    return Lease && Item && Lease->ArrayDim == 1 && Item->ArrayDim == 1;
}

bool ValidateEntry(UFunction* Function, int32 Kind, UScriptStruct* Capture)
{
    if (!Function) return false;
    int32 Integers = 0, Structs = 0, Returns = 0;
    bool bSawArgument = false;
    for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
    {
        if (auto* Property = CastField<FStructProperty>(*It))
        {
            if (!Capture || bSawArgument || Structs++ != 0 || Property->Struct != Capture
                || !Property->HasAnyPropertyFlags(CPF_ReferenceParm)) return false;
        }
        else if (It->IsA<FIntProperty>() && It->ArrayDim == 1)
        {
            bSawArgument = true;
            if (It->HasAnyPropertyFlags(CPF_ReturnParm)) ++Returns;
            else
            {
                if (It->HasAnyPropertyFlags(CPF_OutParm | CPF_ReferenceParm)) return false;
                ++Integers;
            }
        }
        else return false;
    }
    return Integers == ((Kind == 1 || Kind == 2 || Kind == 4) ? 1 : 0)
        && Returns == (Kind == 2 ? 1 : 0) && Structs == (Capture ? 1 : 0);
}

bool Bind(asIScriptGeneric& Generic)
{
    if (bStopping || (Generic.GetArgCount() != 4 && Generic.GetArgCount() != 5)) return false;
    auto* Type = Generic.GetEngine()->GetTypeInfoById(Generic.GetArgTypeId(2));
    const int32* Kind = NativeTypes.Find(Type);
    auto* Owner = static_cast<UObject*>(Generic.GetArgObject(0));
    auto* Name = static_cast<FName*>(Generic.GetArgAddress(1));
    void* Delegate = Generic.GetArgAddress(2);
    if (!Kind || !IsValid(Owner) || !Name || !Delegate) return false;
    const int32 HandleIndex = Generic.GetArgCount() - 1;
    void* HandleAddress = Generic.GetArgAddress(HandleIndex);
    FUInt64Property *Lease = nullptr, *Item = nullptr;
    if (!HandleFields(Generic.GetEngine(), Generic.GetArgTypeId(HandleIndex), HandleAddress, Lease, Item)) return false;
    Lease->SetPropertyValue_InContainer(HandleAddress, 0);
    Item->SetPropertyValue_InContainer(HandleAddress, 0);
    UScriptStruct* CaptureType = nullptr;
    if (Generic.GetArgCount() == 5)
    {
        const auto Usage = FAngelscriptTypeUsage::FromTypeId(Generic.GetArgTypeId(3));
        CaptureType = Cast<UScriptStruct>(Usage.GetUnrealStruct());
        if (!CaptureType || !Generic.GetArgAddress(3)) return false;
    }
    auto* Function = Owner->FindFunction(*Name);
    if (!ValidateEntry(Function, *Kind, CaptureType)) return false;
    FNativeCapture Capture;
    Capture.Owner = Owner;
    Capture.Function = Function;
    if (CaptureType) Capture.Value.InitializeAs(CaptureType, static_cast<const uint8*>(Generic.GetArgAddress(3)));
    FNativeDelegateHandle Handle;
    switch (*Kind)
    {
    case 0: Handle = static_cast<FNativeVoidDelegateValue*>(Delegate)->BindOwnedLambda(Owner, TNativeCall<void, false>(Capture)); break;
    case 1: Handle = static_cast<FNativeVoidIntDelegateValue*>(Delegate)->BindOwnedLambda(Owner, TNativeCall<void, true>(Capture)); break;
    case 2: Handle = static_cast<FNativeIntIntDelegateValue*>(Delegate)->BindOwnedLambda(Owner, TNativeCall<int32, true>(Capture)); break;
    case 3: Handle = static_cast<FNativeVoidMulticastDelegateValue*>(Delegate)->AddOwnedLambda(Owner, TNativeCall<void, false>(Capture)); break;
    case 4: Handle = static_cast<FNativeVoidIntMulticastDelegateValue*>(Delegate)->AddOwnedLambda(Owner, TNativeCall<void, true>(Capture)); break;
    }
    Lease->SetPropertyValue_InContainer(HandleAddress, Handle.Lease);
    Item->SetPropertyValue_InContainer(HandleAddress, Handle.Item);
    return Handle.Lease != 0;
}
}
uint64 GetNativeDelegateCaptureGeneration() { return CaptureGeneration; }
void RegisterNativeDelegateProviderType(asITypeInfo* Type, int32 Kind) { NativeTypes.Add(Type, Kind); }
void StartNativeDelegateProvider()
{
    if (ProviderHandle.IsValid() || NativeTypes.IsEmpty()) return;
    bStopping = false;
    FNativeDelegateProvider Provider;
    Provider.IsNativeType = [](const asITypeInfo* Type) { return !bStopping && NativeTypes.Contains(Type); };
    Provider.Bind = Bind;
    Provider.InvalidateCaptures = InvalidateCaptures;
    ProviderHandle = RegisterNativeDelegateProvider(FAngelscriptManager::Get().GetScriptEngine(), MoveTemp(Provider));
    checkf(ProviderHandle.IsValid(), TEXT("MBC native delegate provider registration failed"));
    if (!PreExitHandle.IsValid()) PreExitHandle = FCoreDelegates::OnEnginePreExit.AddLambda([] { StopNativeDelegateProvider(); });
}
AngelscriptCoreExtensionPoints::ERemoveResult StopNativeDelegateProvider()
{
    bStopping = true;
    if (!ProviderHandle.IsValid()) return ERemoveResult::Removed;
    const auto Result = UnregisterNativeDelegateProvider(ProviderHandle);
    if (Result == ERemoveResult::Busy)
    {
        if (!StopTicker.IsValid()) StopTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
        {
            const bool bRetry = StopNativeDelegateProvider() == ERemoveResult::Busy;
            if (!bRetry) StopTicker.Reset();
            return bRetry;
        }));
        return Result;
    }
    ProviderHandle.Reset();
    InvalidateCaptures();
    return Result;
}
void FinishNativeDelegateProviderShutdown()
{
    // Dynamic unloading is disabled. A reentrant shutdown cannot safely return
    // to ModuleManager while provider callbacks still reference this module.
    const auto Result = StopNativeDelegateProvider();
    if (Result == ERemoveResult::Busy)
        UE_LOG(LogTemp, Fatal, TEXT("MBC provider shutdown must retry after the outer callback returns"));
    if (StopTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(StopTicker);
    StopTicker.Reset();
    FCoreDelegates::OnEnginePreExit.Remove(PreExitHandle);
    PreExitHandle.Reset();
}
void RemoveNativeLambdaHandle(asIScriptGeneric* Generic)
{
    FUInt64Property *Lease = nullptr, *Item = nullptr;
    void* Address = Generic->GetArgAddress(0);
    if (!HandleFields(Generic->GetEngine(), Generic->GetArgTypeId(0), Address, Lease, Item))
    {
        FAngelscriptManager::Throw("Native delegate requires a native or script lambda handle.");
        return;
    }
    const FNativeDelegateHandle Handle { Lease->GetPropertyValue_InContainer(Address), Item->GetPropertyValue_InContainer(Address) };
    const int32* Kind = NativeTypes.Find(Generic->GetFunction()->GetObjectType());
    if (!Kind) return;
    switch (*Kind)
    {
    case 0: static_cast<FNativeVoidDelegateValue*>(Generic->GetObject())->Remove(Handle); break;
    case 1: static_cast<FNativeVoidIntDelegateValue*>(Generic->GetObject())->Remove(Handle); break;
    case 2: static_cast<FNativeIntIntDelegateValue*>(Generic->GetObject())->Remove(Handle); break;
    case 3: static_cast<FNativeVoidMulticastDelegateValue*>(Generic->GetObject())->Remove(Handle); break;
    case 4: static_cast<FNativeVoidIntMulticastDelegateValue*>(Generic->GetObject())->Remove(Handle); break;
    }
}
}
