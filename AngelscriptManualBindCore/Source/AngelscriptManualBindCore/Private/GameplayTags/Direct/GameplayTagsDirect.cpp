// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "GameplayTags/GameplayTagsDirect.h"

#include "AngelscriptBinds.h"
#include "AngelscriptManager.h"
#include "GameplayTagContainer.h"

namespace AngelscriptAutoBind::Direct
{
	namespace GameplayTagsPrivate
	{
		struct FKnownBinding
		{
			const TCHAR* Name;
			const TCHAR* Signature;
			const TCHAR* ReturnType;
			const TCHAR* ParameterType;
			asDWORD ReturnFlags;
			asDWORD ParameterFlags;
			bool bReadOnly;
			const TCHAR* ContainingType;
			const TCHAR* BindingId;
			const TCHAR* Fingerprint;
			bool bType;
		};

		constexpr FKnownBinding Known[] = {
			{TEXT("FGameplayTag"), TEXT("type"), nullptr, nullptr, 0, 0, false, TEXT("FGameplayTag"), TEXT("ASAB.Binding.v1|module=12:GameplayTags|name=12:FGameplayTag|signature=4:type|kind=0"), TEXT("ASAB.Fingerprint.v1|module=12:GameplayTags|name=12:FGameplayTag|signature=4:type|kind=0|script-module=12:GameplayTags|script-name=12:FGameplayTag|script-signature=4:type|ownership=2|public=1|blueprint=0|overrideable=0|read=0|write=0|const=0|bitfield=0|static=0|array=0|reflected=0|disposition=1"), true},
			{TEXT("FGameplayTagContainer"), TEXT("type"), nullptr, nullptr, 0, 0, false, TEXT("FGameplayTagContainer"), TEXT("ASAB.Binding.v1|module=12:GameplayTags|name=21:FGameplayTagContainer|signature=4:type|kind=0"), TEXT("ASAB.Fingerprint.v1|module=12:GameplayTags|name=21:FGameplayTagContainer|signature=4:type|kind=0|script-module=12:GameplayTags|script-name=21:FGameplayTagContainer|script-signature=4:type|ownership=2|public=1|blueprint=0|overrideable=0|read=0|write=0|const=0|bitfield=0|static=0|array=0|reflected=0|disposition=1"), true},
			{TEXT("IsValidIndex"), TEXT("bool(int32) const"), TEXT("bool"), TEXT("int32"), 0, 0, true, TEXT("FGameplayTagContainer"), TEXT("ASAB.Binding.v1|module=12:GameplayTags|name=35:FGameplayTagContainer::IsValidIndex|signature=17:bool(int32) const|kind=2"), TEXT("ASAB.Fingerprint.v1|module=12:GameplayTags|name=35:FGameplayTagContainer::IsValidIndex|signature=17:bool(int32) const|kind=2|script-module=12:GameplayTags|script-name=35:FGameplayTagContainer::IsValidIndex|script-signature=17:bool(int32) const|ownership=2|public=1|blueprint=0|overrideable=0|read=0|write=0|const=1|bitfield=0|static=0|array=0|reflected=0|disposition=0"), false},
			{TEXT("GetByIndex"), TEXT("FGameplayTag(int32) const"), TEXT("FGameplayTag"), TEXT("int32"), 0, 0, true, TEXT("FGameplayTagContainer"), TEXT("ASAB.Binding.v1|module=12:GameplayTags|name=33:FGameplayTagContainer::GetByIndex|signature=25:FGameplayTag(int32) const|kind=2"), TEXT("ASAB.Fingerprint.v1|module=12:GameplayTags|name=33:FGameplayTagContainer::GetByIndex|signature=25:FGameplayTag(int32) const|kind=2|script-module=12:GameplayTags|script-name=33:FGameplayTagContainer::GetByIndex|script-signature=25:FGameplayTag(int32) const|ownership=2|public=1|blueprint=0|overrideable=0|read=0|write=0|const=1|bitfield=0|static=0|array=0|reflected=0|disposition=0"), false}
		};
		TMap<FString, FString> ProvenanceLedger;

		FString MakeRegistrationKey(
			const FString& ScriptModule,
			const FString& ScriptQualifiedName,
			const FString& ScriptSignature)
		{
			return FString::Printf(
				TEXT("ASAB.Registration.v1|module=%d:%s|name=%d:%s|signature=%d:%s"),
				ScriptModule.Len(), *ScriptModule,
				ScriptQualifiedName.Len(), *ScriptQualifiedName,
				ScriptSignature.Len(), *ScriptSignature);
		}

		const FKnownBinding* FindKnown(const FAdapterBindingRequest& Request)
		{
			const FString ExpectedRegistrationKey = MakeRegistrationKey(
				Request.ScriptModule, Request.ScriptQualifiedName, Request.ScriptSignature);
			for (const FKnownBinding& Candidate : Known)
			{
				const FString ExpectedQualifiedName = Candidate.bType
					? FString(Candidate.ContainingType)
					: FString::Printf(TEXT("%s::%s"), Candidate.ContainingType, Candidate.Name);
				if (Request.BindingId == Candidate.BindingId
					&& Request.RegistrationKey == ExpectedRegistrationKey
					&& Request.Fingerprint == Candidate.Fingerprint
					&& ((Candidate.bType && Request.Kind == EAdapterBindingKind::TypeEvidence)
						|| (!Candidate.bType && Request.Kind == EAdapterBindingKind::GameplayTagsMethod))
					&& Request.bTypeEvidence == Candidate.bType
					&& Request.ScriptQualifiedName == ExpectedQualifiedName
					&& Request.ScriptSignature == Candidate.Signature)
				{
					return &Candidate;
				}
			}
			return nullptr;
		}

		asIScriptFunction* FindUniqueMethod(asITypeInfo* Type, asIScriptEngine* Engine, const FKnownBinding& KnownBinding, bool& bHadParamError, bool& bHadMultiple)
		{
			bHadParamError = false;
			bHadMultiple = false;
			FTCHARToUTF8 ReturnType(*FString(KnownBinding.ReturnType));
			FTCHARToUTF8 ParamType(*FString(KnownBinding.ParameterType));
			const int ExpectedReturnTypeId = Engine->GetTypeIdByDecl(ReturnType.Get());
			const int ExpectedParamTypeId = Engine->GetTypeIdByDecl(ParamType.Get());
			if (ExpectedReturnTypeId < 0 || ExpectedParamTypeId < 0)
			{
				bHadParamError = true;
				return nullptr;
			}
			asIScriptFunction* Match = nullptr;
			for (asUINT Index = 0; Index < Type->GetMethodCount(); ++Index)
			{
				asIScriptFunction* Candidate = Type->GetMethodByIndex(Index);
				if (Candidate == nullptr || FString(ANSI_TO_TCHAR(Candidate->GetName())) != KnownBinding.Name
					|| Candidate->GetFuncType() != asFUNC_SYSTEM || Candidate->GetObjectType() != Type
					|| !Candidate->IsReadOnly() || Candidate->GetParamCount() != 1)
				{
					continue;
				}
				asDWORD ReturnFlags = 0;
				if (Candidate->GetReturnTypeId(&ReturnFlags) != ExpectedReturnTypeId || ReturnFlags != KnownBinding.ReturnFlags)
				{
					continue;
				}
				int ParamTypeId = 0;
				asDWORD ParamFlags = 0;
				if (Candidate->GetParam(0, &ParamTypeId, &ParamFlags) < 0)
				{
					bHadParamError = true;
					continue;
				}
				if (ParamTypeId != ExpectedParamTypeId || ParamFlags != KnownBinding.ParameterFlags)
				{
					continue;
				}
				if (Match != nullptr)
				{
					bHadMultiple = true;
					return nullptr;
				}
				Match = Candidate;
			}
			return Match;
		}

		asITypeInfo* GetType(const FString& Name)
		{
			asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
			if (Engine == nullptr)
			{
				return nullptr;
			}
			FTCHARToUTF8 TypeName(*Name);
			return Engine->GetTypeInfoByDecl(TypeName.Get());
		}

	}


	AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_GameplayTagsCurated(
		static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1200, []
	{
		for (const auto& Binding : GameplayTagsPrivate::Known)
		{
			if (Binding.bType) continue;
			FAdapterBindingRequest Request;
			Request.BindingId = Binding.BindingId;
			Request.Fingerprint = Binding.Fingerprint;
			Request.ScriptModule = TEXT("GameplayTags");
			Request.ScriptQualifiedName = FString(TEXT("FGameplayTagContainer::")) + Binding.Name;
			Request.ScriptSignature = Binding.Signature;
			Request.Kind = EAdapterBindingKind::GameplayTagsMethod;
			Request.RegistrationKey = FString::Printf(
				TEXT("ASAB.Registration.v1|module=%d:%s|name=%d:%s|signature=%d:%s"),
				Request.ScriptModule.Len(), *Request.ScriptModule,
				Request.ScriptQualifiedName.Len(), *Request.ScriptQualifiedName,
				Request.ScriptSignature.Len(), *Request.ScriptSignature);
			FString Reason;
			const bool bRegistered = RegisterGameplayTags(Request, 0, Reason);
			checkf(bRegistered, TEXT("GameplayTags curated binding rejected: %s"), *Reason);
			const bool bRecorded = bRegistered && RegisterAutoBindRequest(Request, 0, Reason);
			checkf(bRecorded, TEXT("GameplayTags curated provenance publication rejected: %s"), *Reason);
		}
	});

	FAdapterProbeResult ProbeGameplayTags(const FAdapterBindingRequest& Request)
	{
		FAdapterProbeResult Result;
		const GameplayTagsPrivate::FKnownBinding* KnownBinding = GameplayTagsPrivate::FindKnown(Request);
		if (KnownBinding == nullptr)
		{
			Result.State = EAdapterProbeState::Unsupported;
			Result.Reason = TEXT("unknown GameplayTags binding key or fingerprint");
			return Result;
		}

		if (KnownBinding->bType)
		{
			Result.State = GameplayTagsPrivate::GetType(Request.ScriptQualifiedName) != nullptr
				? EAdapterProbeState::ExactExisting
				: EAdapterProbeState::Missing;
			Result.Reason = Result.State == EAdapterProbeState::ExactExisting
				? TEXT("exact existing type found")
				: TEXT("required type is not registered yet");
			return Result;
		}

		const int32 Separator = Request.ScriptQualifiedName.Find(TEXT("::"));
		const FString TypeName = Separator == INDEX_NONE ? Request.ScriptQualifiedName : Request.ScriptQualifiedName.Left(Separator);
		asITypeInfo* Type = GameplayTagsPrivate::GetType(TypeName);
		if (Type == nullptr)
		{
			Result.State = EAdapterProbeState::Missing;
			Result.Reason = TEXT("containing GameplayTags type is not registered yet");
			return Result;
		}
		bool bHadParamError = false;
		bool bHadMultiple = false;
		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		asIScriptFunction* Method = Engine == nullptr ? nullptr : GameplayTagsPrivate::FindUniqueMethod(Type, Engine, *KnownBinding, bHadParamError, bHadMultiple);
		if (bHadParamError || bHadMultiple)
		{
			Result.State = EAdapterProbeState::Unsupported;
			Result.Reason = bHadMultiple ? TEXT("multiple exact method shapes found") : TEXT("method parameter probe failed");
			return Result;
		}
		const bool bMethodPresent = Method != nullptr;
		const FString* ExistingProvenance = GameplayTagsPrivate::ProvenanceLedger.Find(Request.BindingId);
		Result.State = !bMethodPresent
			? EAdapterProbeState::Missing
			: (ExistingProvenance != nullptr
				? EAdapterProbeState::ExactExisting
				: EAdapterProbeState::UnknownOwner);
		Result.Reason = Result.State == EAdapterProbeState::ExactExisting
			? (ExistingProvenance->Contains(TEXT("route=generated-direct"))
				? TEXT("exact existing method has a generated direct provenance owner")
				: TEXT("exact existing method registered by AutoBind provenance"))
			: (Result.State == EAdapterProbeState::UnknownOwner
				? TEXT("exact method exists but its owner is not proven")
				: TEXT("exact method declaration is not registered"));
		return Result;
	}

	bool RegisterGameplayTags(const FAdapterBindingRequest& Request, uint64 Epoch, FString& OutReason)
	{
		(void)Epoch;
		const GameplayTagsPrivate::FKnownBinding* KnownBinding = GameplayTagsPrivate::FindKnown(Request);
		if (KnownBinding == nullptr || KnownBinding->bType)
		{
			OutReason = TEXT("only known GameplayTags method candidates can be registered");
			return false;
		}
		const FAdapterProbeResult Existing = ProbeGameplayTags(Request);
		if (Existing.State == EAdapterProbeState::ExactExisting)
		{
			OutReason = TEXT("exact existing method; registration skipped");
			return true;
		}
		if (Existing.State != EAdapterProbeState::Missing)
		{
			OutReason = Existing.Reason;
			return false;
		}

		int32 FunctionId = INDEX_NONE;
		if (Request.ScriptQualifiedName == TEXT("FGameplayTagContainer::IsValidIndex"))
		{
			auto Binds = FAngelscriptBinds::ExistingClass("FGameplayTagContainer");
			FunctionId = Binds.Method("bool IsValidIndex(int32 __any_implicit_integer Index) const", METHOD_NOJIT(FGameplayTagContainer, IsValidIndex));
			if (FunctionId < 0)
			{
				OutReason = FString::Printf(TEXT("IsValidIndex bind failed with code %d"), FunctionId);
				return false;
			}
		}
		else if (Request.ScriptQualifiedName == TEXT("FGameplayTagContainer::GetByIndex"))
		{
			auto Binds = FAngelscriptBinds::ExistingClass("FGameplayTagContainer");
			FunctionId = Binds.Method("FGameplayTag GetByIndex(int32 __any_implicit_integer Index) const", METHOD_NOJIT(FGameplayTagContainer, GetByIndex));
			if (FunctionId < 0)
			{
				OutReason = FString::Printf(TEXT("GetByIndex bind failed with code %d"), FunctionId);
				return false;
			}
		}
		else
		{
			OutReason = TEXT("unsupported GameplayTags method");
			return false;
		}
		UE_LOG(LogTemp, Display, TEXT("BindReg native registration code=%d name=%s signature=%s"), FunctionId, *Request.ScriptQualifiedName, *Request.ScriptSignature);
		asIScriptFunction* BoundFunction = FAngelscriptBinds::GetPreviousBind();
		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		asITypeInfo* ExpectedObjectType = GameplayTagsPrivate::GetType(TEXT("FGameplayTagContainer"));
		if (BoundFunction == nullptr
			|| Engine == nullptr
			|| Engine->GetFunctionById(FunctionId) != BoundFunction
			|| BoundFunction->GetFuncType() != asFUNC_SYSTEM
			|| BoundFunction->GetObjectType() == nullptr
			|| BoundFunction->GetObjectType() != ExpectedObjectType
			|| FCStringAnsi::Stricmp(BoundFunction->GetObjectType()->GetName(), "FGameplayTagContainer") != 0)
		{
			OutReason = TEXT("Public bind did not expose the expected system/object function");
			return false;
		}
		GameplayTagsPrivate::ProvenanceLedger.Add(Request.BindingId, FString::Printf(TEXT("epoch=%llu|registration=%s|origin=autobind"), Epoch, *Request.RegistrationKey));
		asITypeInfo* RequeryType = GameplayTagsPrivate::GetType(TEXT("FGameplayTagContainer"));
		bool bHadParamError = false;
		bool bHadMultiple = false;
		asIScriptFunction* RequeryFunction = RequeryType == nullptr
			? nullptr
			: GameplayTagsPrivate::FindUniqueMethod(RequeryType, Engine, *KnownBinding, bHadParamError, bHadMultiple);
		if (bHadParamError || bHadMultiple || RequeryFunction != BoundFunction)
		{
			GameplayTagsPrivate::ProvenanceLedger.Remove(Request.BindingId);
			OutReason = TEXT("requery function identity differs from GetPreviousBind");
			return false;
		}
		const FAdapterProbeResult Requery = ProbeGameplayTags(Request);
		if (Requery.State != EAdapterProbeState::ExactExisting)
		{
			GameplayTagsPrivate::ProvenanceLedger.Remove(Request.BindingId);
			OutReason = TEXT("Public bind returned without an exact method requery");
			return false;
		}
		OutReason = TEXT("GameplayTags Public FAngelscriptBinds method registered");
		return true;
	}

	bool RecordGeneratedDirectProvenance(const FString& ScriptQualifiedName, int32 FunctionId)
	{
		if (!IsInGameThread())
		{
			return false;
		}

		const GameplayTagsPrivate::FKnownBinding* KnownBinding = nullptr;
		for (const GameplayTagsPrivate::FKnownBinding& Candidate : GameplayTagsPrivate::Known)
		{
			if (Candidate.bType)
			{
				continue;
			}
			const FString ExpectedQualifiedName = FString::Printf(TEXT("%s::%s"), Candidate.ContainingType, Candidate.Name);
			if (ScriptQualifiedName == ExpectedQualifiedName)
			{
				KnownBinding = &Candidate;
				break;
			}
		}
		if (KnownBinding == nullptr)
		{
			return false;
		}

		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		asITypeInfo* Type = GameplayTagsPrivate::GetType(TEXT("FGameplayTagContainer"));
		bool bHadParamError = false;
		bool bHadMultiple = false;
		asIScriptFunction* RegisteredFunction = Engine == nullptr || Type == nullptr
			? nullptr
			: GameplayTagsPrivate::FindUniqueMethod(Type, Engine, *KnownBinding, bHadParamError, bHadMultiple);
		if (bHadParamError || bHadMultiple || RegisteredFunction == nullptr
			|| Engine->GetFunctionById(FunctionId) != RegisteredFunction)
		{
			return false;
		}

		const FString BindingId(KnownBinding->BindingId);
		const FString RegistrationKey = GameplayTagsPrivate::MakeRegistrationKey(
			TEXT("GameplayTags"), ScriptQualifiedName, KnownBinding->Signature);
		const FString Provenance = FString::Printf(
			TEXT("registration=%s|origin=autobind-generated-direct|route=generated-direct"),
			*RegistrationKey);
		if (const FString* Existing = GameplayTagsPrivate::ProvenanceLedger.Find(BindingId))
		{
			return *Existing == Provenance;
		}
		GameplayTagsPrivate::ProvenanceLedger.Add(BindingId, Provenance);
		return true;
	}

	const TMap<FString, FString>& GetGameplayTagsProvenanceLedger()
	{
		static const TMap<FString, FString> EmptyLedger;
		if (!IsInGameThread())
		{
			return EmptyLedger;
		}
		return GameplayTagsPrivate::ProvenanceLedger;
	}
}
