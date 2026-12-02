// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "EnhancedInputDirect.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "AngelscriptManager.h"
#include "AngelscriptManualBindCoreFoundationPointers.h"
#include "AngelscriptManualBindCoreFoundationTypes.h"
#include "UserSettings/EnhancedInputUserSettings.h"

namespace AngelscriptAutoBind::Direct
{
	namespace EnhancedInputPrivate
	{
        // Same borrowed-view contract as the GAS target-data views: the caller
        // must not retain a view after its profile or mapping storage changes.
        // Lease destruction releases wrapper state, never the native mapping.
        Foundation::FScriptBorrowedPointer BorrowKeyMapping(FPlayerKeyMapping* Mapping)
        {
            static uint64 CacheEpoch = 0;
            static TMap<FPlayerKeyMapping*, Foundation::FPointerLeaseOwner> Leases;
            const uint64 Epoch = Foundation::GetRuntimeEpoch();
            if (Epoch != CacheEpoch)
            {
                Leases.Empty();
                CacheEpoch = Epoch;
            }
            Foundation::FTypeSnapshot Snapshot;
            Foundation::FScriptBorrowedPointer View;
            if (!Foundation::ResolveTypeByDeclaration(TEXT("FPlayerKeyMapping"), Snapshot)) return View;
            if (!Mapping)
            {
                Foundation::InitializeBorrowedPointer(View, Snapshot.Token);
                return View;
            }
            if (auto* Existing = Leases.Find(Mapping)) return Existing->Borrow();
            return Leases.Add(Mapping, Foundation::FPointerLeaseOwner(Mapping, Snapshot.Token)).Borrow();
        }

		struct FKnownBinding
		{
			const TCHAR* Name;
			const TCHAR* Signature;
			const TCHAR* BindingId;
			const TCHAR* NameFingerprint;
			uint32 Decision;
			const TCHAR* DecisionName;
			const TCHAR* FinalName;
			const TCHAR* Reason;
			bool bType;
			bool bNative;
		};

		constexpr const TCHAR* HeaderSha = TEXT("6e0fd6a449740a3b1599e35508aff6893c73bdc5c1b7bfec31da6edce1a52459");
		constexpr const TCHAR* Owner = TEXT("UEnhancedPlayerMappableKeyProfile");
		constexpr const TCHAR* NativeId = TEXT("ASAB.Binding.v1|module=13:EnhancedInput|name=49:UEnhancedPlayerMappableKeyProfile::FindKeyMapping|signature=50:FPlayerKeyMapping*(const FMapPlayerKeyArgs&) const|kind=2");
		constexpr const TCHAR* K2Id = TEXT("ASAB.Binding.v1|module=13:EnhancedInput|name=52:UEnhancedPlayerMappableKeyProfile::K2_FindKeyMapping|signature=55:void(FPlayerKeyMapping&,const FMapPlayerKeyArgs&) const|kind=2");
		constexpr const TCHAR* NativeSignature = TEXT("canonical-profile=39:angelscript-canonical-call-signature-v1|hidden-transform=36:angelscript-hidden-call-transform-v1|shape=2|const=1|return=26:TRawPtr<FPlayerKeyMapping>|params=1|param=17:FMapPlayerKeyArgs|direction=2:in");
		constexpr const TCHAR* K2Signature = TEXT("canonical-profile=39:angelscript-canonical-call-signature-v1|hidden-transform=36:angelscript-hidden-call-transform-v1|shape=2|const=1|return=4:void|params=2|param=17:FPlayerKeyMapping|direction=3:out|param=17:FMapPlayerKeyArgs|direction=2:in");
		TMap<FString, FString> ProvenanceLedger;

		FString MakeEnhancedInputFingerprintV2(const FKnownBinding& Binding)
		{
			return FString::Printf(
				TEXT("ASAB.EnhancedInputFingerprint.v2|name-arbitration=%d:%s|decision=%u:%s|final-name=%d:%s|canonical-signature=%d:%s|reason=%d:%s|header-sha256=%d:%s|virtual=1|as-overrideable=0|no-as-override"),
				FCString::Strlen(Binding.NameFingerprint), Binding.NameFingerprint,
				Binding.Decision, Binding.DecisionName,
				FCString::Strlen(Binding.FinalName), Binding.FinalName,
				FCString::Strlen(Binding.Signature), Binding.Signature,
				FCString::Strlen(Binding.Reason), Binding.Reason,
				FCString::Strlen(HeaderSha), HeaderSha);
		}

		FString ExpectedRegistrationKey(const FString& Name, const FString& Signature)
		{
			return FString::Printf(TEXT("ASAB.Registration.v1|module=13:EnhancedInput|name=%d:%s|signature=%d:%s"), Name.Len(), *Name, Signature.Len(), *Signature);
		}

		static const FKnownBinding KnownBindings[] = {
			{TEXT("UEnhancedPlayerMappableKeyProfile"), TEXT("type"), TEXT("ASAB.Binding.v1|module=13:EnhancedInput|name=33:UEnhancedPlayerMappableKeyProfile|signature=4:type|kind=0"), nullptr, 0, nullptr, nullptr, nullptr, true, false},
			{TEXT("FPlayerKeyMapping"), TEXT("type"), TEXT("ASAB.Binding.v1|module=13:EnhancedInput|name=17:FPlayerKeyMapping|signature=4:type|kind=0"), nullptr, 0, nullptr, nullptr, nullptr, true, false},
			{TEXT("FMapPlayerKeyArgs"), TEXT("type"), TEXT("ASAB.Binding.v1|module=13:EnhancedInput|name=17:FMapPlayerKeyArgs|signature=4:type|kind=0"), nullptr, 0, nullptr, nullptr, nullptr, true, false},
			{TEXT("FindKeyMapping"), NativeSignature, NativeId, TEXT("ASAB.NameFingerprint.v1.sha1=096e5c7b10f462ef9fe190960b0a8cf2c723531f"), 2, TEXT("overload-coexistence"), TEXT("FindKeyMapping"), TEXT("name-collision-overload-coexistence"), false, true},
			{TEXT("FindKeyMapping"), K2Signature, K2Id, TEXT("ASAB.NameFingerprint.v1.sha1=7808b9764e6f8a9221499b62e0e60b33a3f76695"), 1, TEXT("reflected-fallback"), TEXT("FindKeyMapping"), TEXT("name-collision-with-reflected"), false, false}
		};

		const FKnownBinding* FindKnown(const FAdapterBindingRequest& Request)
		{

			for (const FKnownBinding& Candidate : KnownBindings)
			{
				const bool bFingerprintMatches = Candidate.bType
					? Request.Fingerprint == FString::Printf(TEXT("ASAB.EnhancedInputTypeFingerprint.v1|module=13:EnhancedInput|type=%d:%s|header-sha256=64:%s|evidence=existing-reflected-type"), FCString::Strlen(Candidate.Name), Candidate.Name, HeaderSha)
					: Request.Fingerprint == MakeEnhancedInputFingerprintV2(Candidate);
				if (Request.BindingId == Candidate.BindingId
					&& bFingerprintMatches
					&& Request.ScriptModule == TEXT("EnhancedInput")
					&& Request.ScriptSignature == Candidate.Signature
					&& Request.ScriptQualifiedName == (Candidate.bType ? FString(Candidate.Name) : FString::Printf(TEXT("%s::FindKeyMapping"), Owner))
					&& Request.RegistrationKey == ExpectedRegistrationKey(Request.ScriptQualifiedName, Request.ScriptSignature)
					&& ((Candidate.bType && Request.Kind == EAdapterBindingKind::TypeEvidence && Request.bTypeEvidence)
						|| (!Candidate.bType && Request.Kind == EAdapterBindingKind::EnhancedInputMethod && !Request.bTypeEvidence)))
				{
					return &Candidate;
				}
			}
			return nullptr;
		}

		asIScriptEngine* GetEngine()
		{
			return FAngelscriptManager::Get().GetScriptEngine();
		}

		asITypeInfo* GetType(const TCHAR* Name)
		{
			asIScriptEngine* Engine = GetEngine();
			if (Engine == nullptr)
			{
				return nullptr;
			}
			FTCHARToUTF8 Decl(Name);
			return Engine->GetTypeInfoByDecl(Decl.Get());
		}

		asIScriptFunction* FindExactMethod(const FKnownBinding& Known, asITypeInfo* OwnerType, bool& bHadMultiple)
		{
			bHadMultiple = false;
			asIScriptEngine* Engine = GetEngine();
			if (Engine == nullptr || OwnerType == nullptr)
			{
				return nullptr;
			}
			FTCHARToUTF8 ReturnDecl(Known.bNative ? TEXT("TRawPtr<FPlayerKeyMapping>") : TEXT("void"));
			FTCHARToUTF8 MappingDecl(TEXT("FPlayerKeyMapping"));
			FTCHARToUTF8 ArgsDecl(TEXT("FMapPlayerKeyArgs"));
			const int ExpectedReturn = Engine->GetTypeIdByDecl(ReturnDecl.Get());
			const int ExpectedMapping = Engine->GetTypeIdByDecl(MappingDecl.Get());
			const int ExpectedArgs = Engine->GetTypeIdByDecl(ArgsDecl.Get());
			if (ExpectedReturn < 0 || ExpectedMapping < 0 || ExpectedArgs < 0)
			{
				return nullptr;
			}
			asIScriptFunction* Match = nullptr;
			for (asUINT Index = 0; Index < OwnerType->GetMethodCount(); ++Index)
			{
				asIScriptFunction* Candidate = OwnerType->GetMethodByIndex(Index);
				if (Candidate == nullptr || FString(ANSI_TO_TCHAR(Candidate->GetName())) != Known.Name
					|| Candidate->GetFuncType() != asFUNC_SYSTEM || Candidate->GetObjectType() != OwnerType
					|| !Candidate->IsReadOnly())
				{
					continue;
				}
				asDWORD ReturnFlags = asTM_NONE;
				if (Candidate->GetReturnTypeId(&ReturnFlags) != ExpectedReturn || ReturnFlags != asTM_NONE)
				{
					continue;
				}
				const int ExpectedParams = Known.bNative ? 1 : 2;
				if (Candidate->GetParamCount() != ExpectedParams)
				{
					continue;
				}
				int ParamType = 0;
				asDWORD ParamFlags = asTM_NONE;
				if (Candidate->GetParam(0, &ParamType, &ParamFlags) < 0
					|| ParamType != (Known.bNative ? ExpectedArgs : ExpectedMapping)
					|| ParamFlags != (Known.bNative ? (asTM_INREF | asTM_CONST) : asTM_OUTREF))
				{
					continue;
				}
				if (!Known.bNative && (Candidate->GetParam(1, &ParamType, &ParamFlags) < 0
					|| ParamType != ExpectedArgs || ParamFlags != (asTM_INREF | asTM_CONST)))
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

		FAdapterProbeResult ProbeMethod(const FAdapterBindingRequest& Request, const FKnownBinding& Known)
		{
			asITypeInfo* OwnerType = GetType(Owner);
			if (OwnerType == nullptr)
			{
				return {EAdapterProbeState::Missing, TEXT("EnhancedInput owner type is not registered yet")};
			}
			bool bHadMultiple = false;
			asIScriptFunction* Method = FindExactMethod(Known, OwnerType, bHadMultiple);
			if (bHadMultiple)
			{
				return {EAdapterProbeState::Unsupported, TEXT("multiple exact EnhancedInput method shapes found")};
			}
			if (Method == nullptr)
			{
				return {EAdapterProbeState::Missing, TEXT("exact EnhancedInput method declaration is not registered")};
			}
			return ProvenanceLedger.Contains(Request.BindingId)
				? FAdapterProbeResult{EAdapterProbeState::ExactExisting, TEXT("exact existing EnhancedInput method registered by AutoBind provenance")}
				: FAdapterProbeResult{EAdapterProbeState::UnknownOwner, TEXT("exact EnhancedInput method exists but its owner is not proven")};
		}
	}


	void BindEnhancedInputCurated()
	{
		for (const auto& Binding : EnhancedInputPrivate::KnownBindings)
		{
			if (!Binding.bNative) continue;
			FAdapterBindingRequest Request;
			Request.BindingId = Binding.BindingId;
			Request.ScriptModule = TEXT("EnhancedInput");
			Request.ScriptQualifiedName = FString(EnhancedInputPrivate::Owner) + TEXT("::FindKeyMapping");
			Request.ScriptSignature = Binding.Signature;
			Request.Kind = EAdapterBindingKind::EnhancedInputMethod;
			Request.Fingerprint = EnhancedInputPrivate::MakeEnhancedInputFingerprintV2(Binding);
			Request.RegistrationKey = EnhancedInputPrivate::ExpectedRegistrationKey(Request.ScriptQualifiedName, Request.ScriptSignature);
			FString Reason;
			const bool bRegistered = RegisterEnhancedInput(Request, 0, Reason);
			checkf(bRegistered, TEXT("EnhancedInput curated binding rejected: %s"), *Reason);
			const bool bRecorded = bRegistered && RegisterAutoBindRequest(Request, 0, Reason);
			checkf(bRecorded, TEXT("EnhancedInput curated provenance publication rejected: %s"), *Reason);
		}
	}

	FAdapterProbeResult ProbeEnhancedInput(const FAdapterBindingRequest& Request)
	{
		const EnhancedInputPrivate::FKnownBinding* Known = EnhancedInputPrivate::FindKnown(Request);
		if (Known == nullptr)
		{
			return {EAdapterProbeState::Unsupported, TEXT("unknown EnhancedInput binding key, shape, or fingerprint")};
		}
		if (Known->bType)
		{
			return EnhancedInputPrivate::GetType(Known->Name) != nullptr
				? FAdapterProbeResult{EAdapterProbeState::ExactExisting, TEXT("exact existing EnhancedInput type prerequisite found")}
				: FAdapterProbeResult{EAdapterProbeState::Missing, TEXT("required EnhancedInput type is not registered yet")};
		}
		return EnhancedInputPrivate::ProbeMethod(Request, *Known);
	}

	bool RegisterEnhancedInput(const FAdapterBindingRequest& Request, uint64 Epoch, FString& OutReason)
	{
		const EnhancedInputPrivate::FKnownBinding* Known = EnhancedInputPrivate::FindKnown(Request);
		if (Known == nullptr || Known->bType || !Known->bNative)
		{
			OutReason = TEXT("only the audited native EnhancedInput method can be registered");
			return false;
		}
		const FAdapterProbeResult Existing = ProbeEnhancedInput(Request);
		if (Existing.State == EAdapterProbeState::ExactExisting)
		{
			OutReason = TEXT("exact existing EnhancedInput method; registration skipped");
			return true;
		}
		if (Existing.State != EAdapterProbeState::Missing)
		{
			OutReason = Existing.Reason;
			return false;
		}
		int32 FunctionId = INDEX_NONE;
		{
			auto Binds = FAngelscriptBinds::ExistingClass("UEnhancedPlayerMappableKeyProfile");
			FunctionId = Binds.Method("TRawPtr<FPlayerKeyMapping> FindKeyMapping(const FMapPlayerKeyArgs&in Args) const",
                [](const UEnhancedPlayerMappableKeyProfile& Profile, const FMapPlayerKeyArgs& Args) -> Foundation::FScriptBorrowedPointer
                {
                    return EnhancedInputPrivate::BorrowKeyMapping(Profile.FindKeyMapping(Args));
                });
            SCRIPT_BIND_DOCUMENTATION("Borrowed mapping view; do not retain after profile destruction or mapping storage changes.\n");
		}
		UE_LOG(LogTemp, Display, TEXT("BindReg native registration code=%d name=%s signature=%s"), FunctionId, *Request.ScriptQualifiedName, *Request.ScriptSignature);
		asIScriptFunction* BoundFunction = FAngelscriptBinds::GetPreviousBind();
		asIScriptEngine* Engine = EnhancedInputPrivate::GetEngine();
		asITypeInfo* OwnerType = EnhancedInputPrivate::GetType(EnhancedInputPrivate::Owner);
		if (FunctionId < 0 || BoundFunction == nullptr || Engine == nullptr || OwnerType == nullptr
			|| Engine->GetFunctionById(FunctionId) != BoundFunction
			|| BoundFunction->GetObjectType() != OwnerType
			|| BoundFunction->GetFuncType() != asFUNC_SYSTEM || BoundFunction->GetParamCount() != 1
			|| !BoundFunction->IsReadOnly())
		{
			OutReason = TEXT("public bind did not expose the exact EnhancedInput native system/object function");
			return false;
		}
		EnhancedInputPrivate::ProvenanceLedger.Add(Request.BindingId, FString::Printf(TEXT("epoch=%llu|registration=%s|origin=autobind|borrowed-return=true|virtual-dispatch=true"), Epoch, *Request.RegistrationKey));
		bool bHadMultiple = false;
		asIScriptFunction* Requery = EnhancedInputPrivate::FindExactMethod(*Known, OwnerType, bHadMultiple);
		if (bHadMultiple || Requery != BoundFunction)
		{
			EnhancedInputPrivate::ProvenanceLedger.Remove(Request.BindingId);
			OutReason = TEXT("requery function identity differs from GetPreviousBind");
			return false;
		}
		const FAdapterProbeResult After = ProbeEnhancedInput(Request);
		if (After.State != EAdapterProbeState::ExactExisting)
		{
			EnhancedInputPrivate::ProvenanceLedger.Remove(Request.BindingId);
			OutReason = TEXT("public bind returned without exact EnhancedInput requery");
			return false;
		}
		OutReason = TEXT("EnhancedInput native virtual method registered with borrowed return");
		return true;
	}

	const TMap<FString, FString>& GetEnhancedInputProvenanceLedger()
	{
		static const TMap<FString, FString> Empty;
		return IsInGameThread() ? EnhancedInputPrivate::ProvenanceLedger : Empty;
	}
}
