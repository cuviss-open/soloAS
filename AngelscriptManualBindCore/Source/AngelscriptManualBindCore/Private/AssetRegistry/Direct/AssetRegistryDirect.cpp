// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AssetRegistry/AssetRegistryDirect.h"

#include "AngelscriptBinds.h"
#include "AngelscriptManager.h"
#include "AssetRegistry/AssetData.h"

namespace AngelscriptAutoBind::Direct
{
	namespace AssetRegistryPrivate
	{
		struct FKnownBinding
		{
			const TCHAR* Name;
			const TCHAR* Signature;
			const TCHAR* ReturnType;
			const TCHAR* BindingId;
			const TCHAR* Fingerprint;
			bool bType;
		};

		// These are deliberately the only two direct header-route claims in the
		// AssetRegistry trial.  The static IsTopLevelAsset(UObject*) overload is
		// excluded by the exact object/const method probe and is never registered.
		constexpr FKnownBinding Known[] = {
			{TEXT("FAssetData"), TEXT("type"), nullptr,
			 TEXT("ASAB.Binding.v1|module=13:AssetRegistry|name=10:FAssetData|signature=4:type|kind=0"),
			 TEXT("ASAB.Fingerprint.v1|module=13:AssetRegistry|name=10:FAssetData|signature=4:type|kind=0|script-module=13:AssetRegistry|script-name=10:FAssetData|script-signature=4:type|ownership=2|public=1|blueprint=0|overrideable=0|read=0|write=0|const=0|bitfield=0|static=0|array=0|reflected=0|disposition=1"), true},
			{TEXT("FPrimaryAssetId"), TEXT("type"), nullptr,
			 TEXT("ASAB.Binding.v1|module=13:AssetRegistry|name=15:FPrimaryAssetId|signature=4:type|kind=0"),
			 TEXT("ASAB.Fingerprint.v1|module=13:AssetRegistry|name=15:FPrimaryAssetId|signature=4:type|kind=0|script-module=13:AssetRegistry|script-name=15:FPrimaryAssetId|script-signature=4:type|ownership=2|public=1|blueprint=0|overrideable=0|read=0|write=0|const=0|bitfield=0|static=0|array=0|reflected=0|disposition=1"), true},
			{TEXT("GetPrimaryAssetId"), TEXT("FPrimaryAssetId() const"), TEXT("FPrimaryAssetId"),
			 TEXT("ASAB.Binding.v1|module=13:AssetRegistry|name=29:FAssetData::GetPrimaryAssetId|signature=23:FPrimaryAssetId() const|kind=2"),
			 TEXT("ASAB.Fingerprint.v1|module=13:AssetRegistry|name=29:FAssetData::GetPrimaryAssetId|signature=23:FPrimaryAssetId() const|kind=2|script-module=13:AssetRegistry|script-name=29:FAssetData::GetPrimaryAssetId|script-signature=23:FPrimaryAssetId() const|ownership=2|public=1|blueprint=0|overrideable=0|read=0|write=0|const=1|bitfield=0|static=0|array=0|reflected=0|disposition=0"), false},
			{TEXT("IsTopLevelAsset"), TEXT("bool() const"), TEXT("bool"),
			 TEXT("ASAB.Binding.v1|module=13:AssetRegistry|name=27:FAssetData::IsTopLevelAsset|signature=12:bool() const|kind=2"),
			 TEXT("ASAB.Fingerprint.v1|module=13:AssetRegistry|name=27:FAssetData::IsTopLevelAsset|signature=12:bool() const|kind=2|script-module=13:AssetRegistry|script-name=27:FAssetData::IsTopLevelAsset|script-signature=12:bool() const|ownership=2|public=1|blueprint=0|overrideable=0|read=0|write=0|const=1|bitfield=0|static=0|array=0|reflected=0|disposition=0"), false}
		};

		TMap<FString, FString> ProvenanceLedger;

		FString ExpectedRegistrationKey(const FAdapterBindingRequest& Request)
		{
			return FString::Printf(
				TEXT("ASAB.Registration.v1|module=%d:%s|name=%d:%s|signature=%d:%s"),
				Request.ScriptModule.Len(), *Request.ScriptModule,
				Request.ScriptQualifiedName.Len(), *Request.ScriptQualifiedName,
				Request.ScriptSignature.Len(), *Request.ScriptSignature);
		}

		const FKnownBinding* FindKnown(const FAdapterBindingRequest& Request)
		{
			for (const FKnownBinding& Candidate : Known)
			{
				const FString ExpectedQualifiedName = Candidate.bType
					? FString(Candidate.Name)
					: FString::Printf(TEXT("FAssetData::%s"), Candidate.Name);
				if (Request.BindingId == Candidate.BindingId
					&& Request.RegistrationKey == ExpectedRegistrationKey(Request)
					&& Request.Fingerprint == Candidate.Fingerprint
					&& Request.ScriptModule == TEXT("AssetRegistry")
					&& Request.ScriptQualifiedName == ExpectedQualifiedName
					&& Request.ScriptSignature == Candidate.Signature
					&& ((Candidate.bType && Request.Kind == EAdapterBindingKind::TypeEvidence)
						|| (!Candidate.bType && Request.Kind == EAdapterBindingKind::AssetRegistryMethod))
					&& Request.bTypeEvidence == Candidate.bType)
				{
					return &Candidate;
				}
			}
			return nullptr;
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

		bool HasUsableTypeId(const FString& Name)
		{
			asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
			if (Engine == nullptr)
			{
				return false;
			}
			FTCHARToUTF8 TypeName(*Name);
			return Engine->GetTypeIdByDecl(TypeName.Get()) >= 0 && Engine->GetTypeInfoByDecl(TypeName.Get()) != nullptr;
		}

		asIScriptFunction* FindUniqueMethod(asITypeInfo* Type, asIScriptEngine* Engine, const FKnownBinding& KnownBinding, bool& bHadParamError, bool& bHadMultiple)
		{
			bHadParamError = false;
			bHadMultiple = false;
			if (Type == nullptr || Engine == nullptr)
			{
				return nullptr;
			}
			FTCHARToUTF8 ReturnType(*FString(KnownBinding.ReturnType));
			const int ExpectedReturnTypeId = Engine->GetTypeIdByDecl(ReturnType.Get());
			if (ExpectedReturnTypeId < 0)
			{
				bHadParamError = true;
				return nullptr;
			}
			asIScriptFunction* Match = nullptr;
			for (asUINT Index = 0; Index < Type->GetMethodCount(); ++Index)
			{
				asIScriptFunction* Candidate = Type->GetMethodByIndex(Index);
				if (Candidate == nullptr
					|| FString(ANSI_TO_TCHAR(Candidate->GetName())) != KnownBinding.Name
					|| Candidate->GetFuncType() != asFUNC_SYSTEM
					|| Candidate->GetObjectType() != Type
					|| !Candidate->IsReadOnly()
					|| Candidate->GetParamCount() != 0)
				{
					continue;
				}
				asDWORD ReturnFlags = 0;
				if (Candidate->GetReturnTypeId(&ReturnFlags) != ExpectedReturnTypeId || ReturnFlags != 0)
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

		FAdapterProbeResult ProbeMethod(const FAdapterBindingRequest& Request, const FKnownBinding& KnownBinding)
		{
			asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
			asITypeInfo* Type = GetType(TEXT("FAssetData"));
			if (Engine == nullptr || Type == nullptr || !HasUsableTypeId(TEXT("FAssetData")))
			{
				return {EAdapterProbeState::Missing, TEXT("FAssetData prerequisite is not registered yet")};
			}
			bool bHadParamError = false;
			bool bHadMultiple = false;
			asIScriptFunction* Method = FindUniqueMethod(Type, Engine, KnownBinding, bHadParamError, bHadMultiple);
			if (bHadParamError || bHadMultiple)
			{
				return {EAdapterProbeState::Unsupported, bHadMultiple ? TEXT("multiple exact AssetRegistry method shapes found") : TEXT("AssetRegistry method parameter probe failed")};
			}
			if (Method == nullptr)
			{
				return {EAdapterProbeState::Missing, TEXT("exact AssetRegistry method declaration is not registered")};
			}
			const bool bOwned = ProvenanceLedger.Contains(Request.BindingId);
			return bOwned
				? FAdapterProbeResult{EAdapterProbeState::ExactExisting, TEXT("exact existing method registered by AutoBind provenance")}
				: FAdapterProbeResult{EAdapterProbeState::UnknownOwner, TEXT("exact method exists but its owner is not proven")};
		}
	}


	AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_AssetRegistryCurated(
		static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1200, []
	{
		for (const auto& Binding : AssetRegistryPrivate::Known)
		{
			if (Binding.bType) continue;
			FAdapterBindingRequest Request;
			Request.BindingId = Binding.BindingId;
			Request.Fingerprint = Binding.Fingerprint;
			Request.ScriptModule = TEXT("AssetRegistry");
			Request.ScriptQualifiedName = FString(TEXT("FAssetData::")) + Binding.Name;
			Request.ScriptSignature = Binding.Signature;
			Request.Kind = EAdapterBindingKind::AssetRegistryMethod;
			Request.RegistrationKey = FString::Printf(
				TEXT("ASAB.Registration.v1|module=%d:%s|name=%d:%s|signature=%d:%s"),
				Request.ScriptModule.Len(), *Request.ScriptModule,
				Request.ScriptQualifiedName.Len(), *Request.ScriptQualifiedName,
				Request.ScriptSignature.Len(), *Request.ScriptSignature);
			FString Reason;
			const bool bRegistered = RegisterAssetRegistry(Request, 0, Reason);
			checkf(bRegistered, TEXT("AssetRegistry curated binding rejected: %s"), *Reason);
			const bool bRecorded = bRegistered && RegisterAutoBindRequest(Request, 0, Reason);
			checkf(bRecorded, TEXT("AssetRegistry curated provenance publication rejected: %s"), *Reason);
		}
	});

	FAdapterProbeResult ProbeAssetRegistry(const FAdapterBindingRequest& Request)
	{
		const AssetRegistryPrivate::FKnownBinding* KnownBinding = AssetRegistryPrivate::FindKnown(Request);
		if (KnownBinding == nullptr)
		{
			return {EAdapterProbeState::Unsupported, TEXT("unknown AssetRegistry binding key, kind, shape, or fingerprint")};
		}
		if (KnownBinding->bType)
		{
			const bool bPresent = AssetRegistryPrivate::HasUsableTypeId(Request.ScriptQualifiedName);
			return {bPresent ? EAdapterProbeState::ExactExisting : EAdapterProbeState::Missing,
				bPresent ? TEXT("exact existing AssetRegistry type prerequisite found; only VM type identity is asserted") : TEXT("required AssetRegistry type is not registered yet")};
		}
		if (!AssetRegistryPrivate::HasUsableTypeId(TEXT("FPrimaryAssetId")))
		{
			return {EAdapterProbeState::Missing, TEXT("FPrimaryAssetId prerequisite is not registered yet")};
		}
		return AssetRegistryPrivate::ProbeMethod(Request, *KnownBinding);
	}

	bool RegisterAssetRegistry(const FAdapterBindingRequest& Request, uint64 Epoch, FString& OutReason)
	{
		const AssetRegistryPrivate::FKnownBinding* KnownBinding = AssetRegistryPrivate::FindKnown(Request);
		if (KnownBinding == nullptr || KnownBinding->bType)
		{
			OutReason = TEXT("only the two known AssetRegistry methods can be registered");
			return false;
		}
		const FAdapterProbeResult Existing = ProbeAssetRegistry(Request);
		if (Existing.State == EAdapterProbeState::ExactExisting)
		{
			OutReason = TEXT("exact existing AssetRegistry method; registration skipped");
			return true;
		}
		if (Existing.State != EAdapterProbeState::Missing)
		{
			OutReason = Existing.Reason;
			return false;
		}

		int32 FunctionId = INDEX_NONE;
		asIScriptFunction* BoundFunction = nullptr;
		if (Request.ScriptQualifiedName == TEXT("FAssetData::GetPrimaryAssetId"))
		{
			auto Binds = FAngelscriptBinds::ExistingClass("FAssetData");
			FunctionId = Binds.Method("FPrimaryAssetId GetPrimaryAssetId() const", METHODPR_NOJIT(FPrimaryAssetId, FAssetData, GetPrimaryAssetId, () const));
		}
		else if (Request.ScriptQualifiedName == TEXT("FAssetData::IsTopLevelAsset"))
		{
			auto Binds = FAngelscriptBinds::ExistingClass("FAssetData");
			FunctionId = Binds.Method("bool IsTopLevelAsset() const", METHODPR_NOJIT(bool, FAssetData, IsTopLevelAsset, () const));
		}
		else
		{
			OutReason = TEXT("unsupported AssetRegistry method");
			return false;
		}
		UE_LOG(LogTemp, Display, TEXT("BindReg native registration code=%d name=%s signature=%s"), FunctionId, *Request.ScriptQualifiedName, *Request.ScriptSignature);
		BoundFunction = FAngelscriptBinds::GetPreviousBind();
		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		asITypeInfo* ExpectedObjectType = AssetRegistryPrivate::GetType(TEXT("FAssetData"));
		if (FunctionId < 0 || BoundFunction == nullptr || Engine == nullptr || ExpectedObjectType == nullptr
			|| Engine->GetFunctionById(FunctionId) != BoundFunction
			|| BoundFunction->GetFuncType() != asFUNC_SYSTEM
			|| BoundFunction->GetObjectType() != ExpectedObjectType
			|| FCStringAnsi::Stricmp(BoundFunction->GetObjectType()->GetName(), "FAssetData") != 0)
		{
			OutReason = TEXT("Public bind did not expose the expected FAssetData system/object function");
			return false;
		}

		AssetRegistryPrivate::ProvenanceLedger.Add(Request.BindingId, FString::Printf(TEXT("epoch=%llu|registration=%s|origin=autobind"), Epoch, *Request.RegistrationKey));
		bool bHadParamError = false;
		bool bHadMultiple = false;
		asIScriptFunction* RequeryFunction = AssetRegistryPrivate::FindUniqueMethod(ExpectedObjectType, Engine, *KnownBinding, bHadParamError, bHadMultiple);
		if (bHadParamError || bHadMultiple || RequeryFunction != BoundFunction)
		{
			AssetRegistryPrivate::ProvenanceLedger.Remove(Request.BindingId);
			OutReason = TEXT("requery function identity differs from GetPreviousBind");
			return false;
		}
		const FAdapterProbeResult Requery = ProbeAssetRegistry(Request);
		if (Requery.State != EAdapterProbeState::ExactExisting)
		{
			AssetRegistryPrivate::ProvenanceLedger.Remove(Request.BindingId);
			OutReason = TEXT("Public bind returned without an exact method requery");
			return false;
		}
		OutReason = TEXT("AssetRegistry Public FAngelscriptBinds method registered");
		return true;
	}

	const TMap<FString, FString>& GetAssetRegistryProvenanceLedger()
	{
		static const TMap<FString, FString> EmptyLedger;
		if (!IsInGameThread())
		{
			return EmptyLedger;
		}
		return AssetRegistryPrivate::ProvenanceLedger;
	}
}
