// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationBindings.h"

#include "AngelscriptManualBindCoreFoundationHealth.h"
#include "AngelscriptManualBindCoreFoundationOperations.h"
#include "AngelscriptManualBindCoreFoundationPointersPrivate.h"
#include "AngelscriptManualBindCoreFoundationSDK.h"

#include "AngelscriptBinds.h"
#include "AngelscriptManager.h"
#include "AngelscriptType.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindFoundationBindings, Log, All);

namespace AngelscriptAutoBind::Foundation
{
	// These verification-only entry points deliberately live in the concrete
	// family translation units.  A same-engine re-entry must inspect the
	// existing Runtime surface without invoking ValueClass/Method registration.
	TArray<FFoundationBindingCapability> VerifyExistingNativeDelegateBindings();
	TArray<FFoundationBindingCapability> VerifyExistingNativeAnyBindings();
	void CommitNativeDelegateBindingEpoch(uint64 Epoch);
	void DiscardNativeDelegateBindingPass();

	namespace
	{
		enum class ERegistrationState : uint8
		{
			NotAttempted,
			Registered,
			Failed,
			Partial
		};

		bool GBindingEnabled = false;
		ERegistrationState GRegistrationState = ERegistrationState::NotAttempted;
		TArray<FFoundationBindingCapability> GCapabilities = {
			{
				TEXT("Foundation.TRawPtr<int>.v1"),
				TEXT("borrowed raw pointer"),
				false,
				false,
				TEXT("VM generic fallback; requires a C++ lease owner; AS has no live-address ingress.")
			},
			{
				TEXT("Foundation.TSharedPtr<int>.v1"),
				TEXT("TSharedPtr"),
				false,
				false,
				TEXT("VM generic fallback; nullable owner with captured epoch operations and game-thread access.")
			},
			{
				TEXT("Foundation.TWeakPtr<int>.v1"),
				TEXT("TWeakPtr"),
				false,
				false,
				TEXT("VM generic fallback; non-owning view over a Foundation TSharedPtr control block.")
			},
			{
				TEXT("Foundation.TUniquePtr<int>.v1"),
				TEXT("TUniquePtr"),
				false,
				false,
				TEXT("VM generic fallback; explicit-transfer-only owner with captured epoch operations and game-thread access.")
			}
		};
		const TArray<FFoundationBindingCapability> GEmptyCapabilities;
		TArray<FFoundationBindingCapability> GEpochAwareCapabilities;
		TArray<FFoundationBindingCapability> GPendingCapabilities;
		TArray<FString> GPendingBindingKeys;
		const void* GPendingBindingEngine = nullptr;
		uint64 GPendingBindingEpoch = 0;
		// Type registration mutates the AngelScript engine irreversibly. This latch
		// is intentionally separate from committed capabilities: failed passes may
		// not publish a ledger, but cannot permit a second ValueClass attempt.
		const void* GPhysicalRegistrationEngine = nullptr;
		bool bPhysicalRegistrationAttempted = false;
		// A failed observation of an immutable same-engine surface invalidates
		// the committed ledger for this engine.  It is deliberately not reset by
		// pass cleanup: the Runtime provides no safe repair/unregister operation.
		bool bCommittedBindingSurfaceInvalidated = false;
		bool bPendingBindingPassValidated = false;
		const void* GFinalizedBindingEngine = nullptr;
		bool bPendingBindingPass = false;
		bool bPendingBindingConflict = false;
		static const TCHAR* const ExpectedBindingKeys[] = {
			TEXT("Foundation.TRawPtr<int>.v1"),
			TEXT("Foundation.TSharedPtr<int>.v1"),
			TEXT("Foundation.TWeakPtr<int>.v1"),
			TEXT("Foundation.TUniquePtr<int>.v1"),
			TEXT("Foundation.NativeDelegate.Void0.v1"),
			TEXT("Foundation.NativeDelegate.Void1Int.v1"),
			TEXT("Foundation.NativeDelegate.Int1Int.v1"),
			TEXT("Foundation.NativeMulticastDelegate.Void0.v1"),
			TEXT("Foundation.NativeMulticastDelegate.Void1Int.v1"),
			TEXT("Foundation.FAnyBuffer.v1"),
			TEXT("Foundation.FSharedPtrAny.v1"),
			TEXT("Foundation.FAny.v1"),
			TEXT("Foundation.FAny.ValueModes.v1"),
			TEXT("Foundation.FAny.UObjectWeak.v1"),
			TEXT("Foundation.FAny.UObjectStrong.v1")};

		bool IsBindingCapabilityPassSuccessful(const FFoundationBindingCapability& Capability)
		{
			if (!Capability.bRegistered)
			{
				return false;
			}
			// Raw pointers are intentionally not script-usable because they have
			// no AS live-address ingress; their successful registration still needs
			// epoch finalization alongside the other Foundation families.
			return Capability.bValueUsable
				|| Capability.DependencyKey == TEXT("Foundation.TRawPtr<int>.v1");
		}

		const void* GetCurrentScriptEngineIdentity()
		{
			return static_cast<const void*>(FAngelscriptManager::Get().GetScriptEngine());
		}

		void BeginBindingPass()
		{
			GPendingCapabilities = GCapabilities;
			GPendingBindingKeys.Reset();
			GPendingBindingEngine = GetCurrentScriptEngineIdentity();
			GPendingBindingEpoch = GetRuntimeEpoch();
			bPendingBindingPass = true;
			bPendingBindingConflict = false;
			bPendingBindingPassValidated = false;
		}

		void ClearBindingPass()
		{
			DiscardNativeDelegateBindingPass();
			GPendingCapabilities.Reset();
			GPendingBindingKeys.Reset();
			GPendingBindingEngine = nullptr;
			GPendingBindingEpoch = 0;
			bPendingBindingPass = false;
			bPendingBindingConflict = false;
			bPendingBindingPassValidated = false;
		}

		TArray<FFoundationBindingCapability>& GetWorkingCapabilities()
		{
			return GPendingCapabilities;
		}

		bool AreBindingPassResultsEquivalent(
			const FFoundationBindingCapability& Left,
			const FFoundationBindingCapability& Right)
		{
			return Left.DependencyKey == Right.DependencyKey
				&& Left.Family == Right.Family
				&& Left.bRegistered == Right.bRegistered
				&& Left.bScriptUsable == Right.bScriptUsable
				&& Left.Reason == Right.Reason
				&& Left.bValueUsable == Right.bValueUsable
				&& Left.bNativeInvokeUsable == Right.bNativeInvokeUsable
				&& Left.bScriptCallbackAvailable == Right.bScriptCallbackAvailable
				&& Left.ScriptName == Right.ScriptName
				&& Left.CanonicalSignature == Right.CanonicalSignature
				&& Left.Fingerprint == Right.Fingerprint
				&& Left.Origin == Right.Origin
				&& Left.OwnerModule == Right.OwnerModule
				&& Left.CollisionDecision == Right.CollisionDecision;
		}

		void ObserveBindingPassKey(const FString& DependencyKey)
		{
			GPendingBindingKeys.AddUnique(DependencyKey);
		}

		bool IsExpectedBindingKey(const FString& DependencyKey)
		{
			for (const TCHAR* ExpectedKey : ExpectedBindingKeys)
			{
				if (DependencyKey == ExpectedKey)
				{
					return true;
				}
			}
			return false;
		}

		bool HasExactExpectedBindingKeySet(const TArray<FString>& BindingKeys)
		{
			if (BindingKeys.Num() != UE_ARRAY_COUNT(ExpectedBindingKeys))
			{
				return false;
			}
			for (const TCHAR* ExpectedKey : ExpectedBindingKeys)
			{
				if (!BindingKeys.ContainsByPredicate(
					[ExpectedKey](const FString& ObservedKey)
					{
						return ObservedKey == ExpectedKey;
					}))
				{
					return false;
				}
			}
			return BindingKeys.ContainsByPredicate(
				[](const FString& ObservedKey)
				{
					return !IsExpectedBindingKey(ObservedKey);
				}) == false;
		}

		void InvalidateCommittedBindingSurface(const TCHAR* Reason)
		{
			bCommittedBindingSurfaceInvalidated = true;
			GRegistrationState = ERegistrationState::Failed;
			for (FFoundationBindingCapability& Capability : GCapabilities)
			{
				Capability.bRegistered = false;
				Capability.bScriptUsable = false;
				Capability.bValueUsable = false;
				Capability.bNativeInvokeUsable = false;
				Capability.bScriptCallbackAvailable = false;
				Capability.RegisteredEpoch = 0;
				Capability.Reason = Reason;
			}
		}

		void ApplyEpochAwareCapabilityState(
			TArray<FFoundationBindingCapability>& Capabilities,
			uint64 CurrentEpoch)
		{
			for (FFoundationBindingCapability& Capability : Capabilities)
			{
				if (Capability.bRegistered && Capability.RegisteredEpoch == 0)
				{
					Capability.bValueUsable = false;
					Capability.bNativeInvokeUsable = false;
					Capability.bScriptUsable = false;
					Capability.bScriptCallbackAvailable = false;
					Capability.Reason = TEXT("foundation-binding-unfinalized");
				}
				else if (Capability.RegisteredEpoch != 0
					&& Capability.RegisteredEpoch != CurrentEpoch)
				{
					Capability.bValueUsable = false;
					Capability.bNativeInvokeUsable = false;
					Capability.bScriptUsable = false;
					Capability.bScriptCallbackAvailable = false;
					Capability.Reason = Capability.Family.StartsWith(TEXT("native-"))
						? TEXT("native-delegate-stale-epoch")
						: TEXT("foundation-binding-stale-epoch");
				}
			}
		}

		TArray<FFoundationBindingCapability> MakeEpochAwareCapabilitySnapshot(uint64 CurrentEpoch)
		{
			TArray<FFoundationBindingCapability> Snapshot = GCapabilities;
			ApplyEpochAwareCapabilityState(Snapshot, CurrentEpoch);
			return Snapshot;
		}

		void MarkCapabilityRegistered(int32 Index, bool bScriptUsable)
		{
			FFoundationBindingCapability& Capability = GetWorkingCapabilities()[Index];
			Capability.bRegistered = true;
			Capability.bScriptUsable = bScriptUsable;
			Capability.bValueUsable = bScriptUsable;
			Capability.bNativeInvokeUsable = false;
			Capability.bScriptCallbackAvailable = false;
			Capability.RegisteredEpoch = GetRuntimeEpoch();
		}

		void MarkCapabilityFailure(int32 Index, const TCHAR* Reason)
		{
			FFoundationBindingCapability& Capability = GetWorkingCapabilities()[Index];
			Capability.bRegistered = false;
			Capability.bScriptUsable = false;
			Capability.bValueUsable = false;
			Capability.bNativeInvokeUsable = false;
			Capability.bScriptCallbackAvailable = false;
			Capability.Reason = Reason;
		}

		struct FPointerMethodParameterExpectation
		{
			const ANSICHAR* TypeDeclaration;
			asDWORD Flags;
		};

		struct FPointerMethodExpectation
		{
			const ANSICHAR* Name;
			const ANSICHAR* ReturnTypeDeclaration;
			asDWORD ReturnFlags;
			const FPointerMethodParameterExpectation* Parameters;
			int32 ParameterCount;
			bool bReadOnly;
		};

		struct FPointerBehaviourExpectation
		{
			asEBehaviours Behaviour;
			const ANSICHAR* ParameterTypeDeclaration;
			asDWORD ParameterFlags;
		};

		struct FPointerTemplateSurface
		{
			const ANSICHAR* BaseName;
			const ANSICHAR* ConcreteDeclaration;
			const TCHAR* DependencyKey;
			const FPointerMethodExpectation* ExpectedMethods;
			int32 ExpectedMethodCount;
			const FPointerBehaviourExpectation* ExpectedBehaviours;
			int32 ExpectedBehaviourCount;
		};

		bool IsPointerPrimitiveTypeId(int TypeId)
		{
			return TypeId >= asTYPEID_BOOL && TypeId <= asTYPEID_FLOAT64;
		}

		bool ArePointerTypeAndFlagsEquivalent(
			int ExpectedTypeId,
			asDWORD ExpectedFlags,
			int ActualTypeId,
			asDWORD ActualFlags)
		{
			if (ExpectedTypeId != ActualTypeId)
			{
				return false;
			}
			// Reference direction and constness are ABI-significant for Foundation
			// callbacks.  By-value primitive constness has no ABI effect and is
			// normalized inconsistently by older Runtime SDKs, so accept only that
			// one harmless normalization just like the first registration verifier.
			const asDWORD ReferenceMask = asTM_INREF | asTM_OUTREF | asTM_INOUTREF;
			if ((ExpectedFlags & ReferenceMask) != (ActualFlags & ReferenceMask))
			{
				return false;
			}
			if ((ExpectedFlags & ReferenceMask) != 0)
			{
				return ExpectedFlags == ActualFlags;
			}
			return IsPointerPrimitiveTypeId(ExpectedTypeId)
				? (ExpectedFlags & ~asTM_CONST) == (ActualFlags & ~asTM_CONST)
				: ExpectedFlags == ActualFlags;
		}

		bool HasExpectedPointerCallbackMetadata(asIScriptFunction* Candidate)
		{
			const SDK::FScriptFunction* InternalFunction =
				static_cast<const SDK::FScriptFunction*>(Candidate);
			return InternalFunction != nullptr
				&& InternalFunction->sysFuncIntf != nullptr
				&& InternalFunction->sysFuncIntf->passFirstParamMetaData
					== SDK::EFirstParamMetaData::ScriptObjectType;
		}

		bool MatchesPointerMethodObjectType(
			asITypeInfo* CandidateObjectType,
			asITypeInfo* ExpectedObjectType,
			bool& bUsesTemplateBaseProjection)
		{
			bUsesTemplateBaseProjection = false;
			if (CandidateObjectType == nullptr || ExpectedObjectType == nullptr)
			{
				return false;
			}
			if (CandidateObjectType == ExpectedObjectType)
			{
				return true;
			}
			// AngelScript projects self-referential template operators such as
			// opEquals onto the exact template base even when enumerated from a
			// concrete instance. Accept only that observed Runtime projection,
			// never a similarly named or unrelated template type.
			const SDK::FObjectType* ExpectedInternal =
				static_cast<const SDK::FObjectType*>(ExpectedObjectType);
			if (ExpectedInternal->templateBaseType
				== static_cast<const SDK::FObjectType*>(CandidateObjectType))
			{
				bUsesTemplateBaseProjection = true;
				return true;
			}
			return false;
		}

		bool MatchesPointerMethodReturnType(
			int ExpectedTypeId,
			asDWORD ExpectedFlags,
			int ActualTypeId,
			asDWORD ActualFlags,
			asITypeInfo* CandidateObjectType,
			asITypeInfo* ExpectedObjectType,
			bool bUsesTemplateBaseProjection,
			asIScriptEngine* Engine)
		{
			if (ArePointerTypeAndFlagsEquivalent(
				ExpectedTypeId, ExpectedFlags, ActualTypeId, ActualFlags))
			{
				return true;
			}
			if (!bUsesTemplateBaseProjection || CandidateObjectType == nullptr
				|| ExpectedObjectType == nullptr || ExpectedFlags != ActualFlags
				|| CandidateObjectType->GetSubTypeCount() != 1
				|| ExpectedObjectType->GetSubTypeCount() != 1)
			{
				return false;
			}
			// The same base projection applies to T parameters, self constructors
			// and cross-template returns such as TWeakPtr<T>::Pin().
			if ((ExpectedTypeId == ExpectedObjectType->GetSubTypeId(0)
				&& ActualTypeId == CandidateObjectType->GetSubTypeId(0))
				|| (ExpectedTypeId == ExpectedObjectType->GetTypeId()
					&& ActualTypeId == CandidateObjectType->GetTypeId()))
			{
				return true;
			}
			asITypeInfo* ExpectedType = Engine->GetTypeInfoById(ExpectedTypeId);
			asITypeInfo* ActualType = Engine->GetTypeInfoById(ActualTypeId);
			if (ExpectedType == nullptr || ActualType == nullptr
				|| ExpectedType->GetSubTypeCount() != 1 || ActualType->GetSubTypeCount() != 1
				|| ExpectedType->GetSubTypeId(0) != ExpectedObjectType->GetSubTypeId(0)
				|| ActualType->GetSubTypeId(0) != CandidateObjectType->GetSubTypeId(0))
			{
				return false;
			}
			const SDK::FObjectType* ExpectedInternal = static_cast<const SDK::FObjectType*>(ExpectedType);
			const SDK::FObjectType* ActualInternal = static_cast<const SDK::FObjectType*>(ActualType);
			return ExpectedInternal->templateBaseType != nullptr
				&& (ExpectedInternal->templateBaseType == ActualInternal
					|| ExpectedInternal->templateBaseType == ActualInternal->templateBaseType);
		}

		bool MatchesPointerMethod(
			asIScriptFunction* Candidate,
			asITypeInfo* ExpectedObjectType,
			asIScriptEngine* Engine,
			const FPointerMethodExpectation& Expected)
		{
			asITypeInfo* CandidateObjectType = Candidate != nullptr
				? Candidate->GetObjectType() : nullptr;
			bool bUsesTemplateBaseProjection = false;
			const bool bBaseMatches = Candidate != nullptr && ExpectedObjectType != nullptr
				&& Engine != nullptr && Candidate->GetFuncType() == asFUNC_SYSTEM
				&& HasExpectedPointerCallbackMetadata(Candidate)
				&& MatchesPointerMethodObjectType(
					CandidateObjectType, ExpectedObjectType, bUsesTemplateBaseProjection)
				&& Candidate->GetName() != nullptr
				&& FCStringAnsi::Strcmp(Candidate->GetName(), Expected.Name) == 0
				&& Candidate->IsReadOnly() == Expected.bReadOnly
				&& Candidate->GetParamCount() == static_cast<asUINT>(Expected.ParameterCount);
			if (!bBaseMatches)
			{
				return false;
			}
			const int ExpectedReturnTypeId = Engine->GetTypeIdByDecl(Expected.ReturnTypeDeclaration);
			if (ExpectedReturnTypeId < 0)
			{
				return false;
			}
			asDWORD ActualReturnFlags = 0;
			const int ActualReturnTypeId = Candidate->GetReturnTypeId(&ActualReturnFlags);
			if (!MatchesPointerMethodReturnType(
				ExpectedReturnTypeId, Expected.ReturnFlags,
				ActualReturnTypeId, ActualReturnFlags,
				CandidateObjectType, ExpectedObjectType, bUsesTemplateBaseProjection, Engine))
			{
				return false;
			}
			for (int32 Index = 0; Index < Expected.ParameterCount; ++Index)
			{
				const FPointerMethodParameterExpectation& Parameter = Expected.Parameters[Index];
				const int ExpectedTypeId = Engine->GetTypeIdByDecl(Parameter.TypeDeclaration);
				int ActualTypeId = -1;
				asDWORD ActualFlags = 0;
				if (ExpectedTypeId < 0
					|| Candidate->GetParam(Index, &ActualTypeId, &ActualFlags) < 0
					|| !MatchesPointerMethodReturnType(
						ExpectedTypeId, Parameter.Flags, ActualTypeId, ActualFlags,
						CandidateObjectType, ExpectedObjectType, bUsesTemplateBaseProjection, Engine))
				{
					return false;
				}
			}
			return true;
		}

		bool MatchesPointerBehaviour(
			asIScriptFunction* Candidate,
			asEBehaviours ActualBehaviour,
			asITypeInfo* ExpectedObjectType,
			asIScriptEngine* Engine,
			const FPointerBehaviourExpectation& Expected)
		{
			bool bUsesTemplateBaseProjection = false;
			if (Candidate == nullptr || ExpectedObjectType == nullptr || Engine == nullptr
				|| ActualBehaviour != Expected.Behaviour
				|| Candidate->GetFuncType() != asFUNC_SYSTEM
				|| !HasExpectedPointerCallbackMetadata(Candidate)
				|| !MatchesPointerMethodObjectType(Candidate->GetObjectType(), ExpectedObjectType, bUsesTemplateBaseProjection)
				|| Candidate->GetReturnTypeId() != Engine->GetTypeIdByDecl("void")
				|| Candidate->GetParamCount() != (Expected.ParameterTypeDeclaration != nullptr ? 1u : 0u))
			{
				return false;
			}
			asDWORD ReturnFlags = 0;
			if (Candidate->GetReturnTypeId(&ReturnFlags) < 0 || ReturnFlags != asTM_NONE)
			{
				return false;
			}
			if (Expected.ParameterTypeDeclaration == nullptr)
			{
				return true;
			}
			int ActualTypeId = -1;
			asDWORD ActualFlags = 0;
			return Engine->GetTypeIdByDecl(Expected.ParameterTypeDeclaration) >= 0
				&& Candidate->GetParam(0, &ActualTypeId, &ActualFlags) >= 0
				&& MatchesPointerMethodReturnType(
					Engine->GetTypeIdByDecl(Expected.ParameterTypeDeclaration),
					Expected.ParameterFlags, ActualTypeId, ActualFlags,
					Candidate->GetObjectType(), ExpectedObjectType, bUsesTemplateBaseProjection, Engine);
		}

		bool MatchesPointerTemplateCallback(
			asIScriptFunction* Candidate,
			asEBehaviours ActualBehaviour)
		{
			// The Runtime validates TemplateCallback's exact bool(int&in,int&out)
			// declaration during first registration. In the public query projection,
			// only its unique behaviour enum and system-call shape remain stable for
			// every concrete template instantiation.
			return Candidate != nullptr
				&& ActualBehaviour == asBEHAVE_TEMPLATE_CALLBACK
				&& Candidate->GetFuncType() == asFUNC_SYSTEM;
		}

		bool ValidateExistingPointerTemplate(
			const FPointerTemplateSurface& Surface,
			FString& OutReason)
		{
			OutReason.Reset();
			asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
			asITypeInfo* TemplateType = Engine != nullptr
				? Engine->GetTypeInfoByName(Surface.BaseName) : nullptr;
			if (TemplateType == nullptr)
			{
				OutReason = FString::Printf(
					TEXT("existing Foundation template '%hs' is missing"), Surface.BaseName);
				return false;
			}
			if ((TemplateType->GetFlags() & asOBJ_TEMPLATE) == 0)
			{
				OutReason = FString::Printf(
					TEXT("existing Foundation template '%hs' is not a template type"), Surface.BaseName);
				return false;
			}
			asITypeInfo* TypeInfo = Engine->GetTypeInfoByDecl(Surface.ConcreteDeclaration);
			int32 TemplateCallbackMatches = 0;
			if (TypeInfo != nullptr)
			{
				for (asUINT Index = 0; Index < TypeInfo->GetBehaviourCount(); ++Index)
				{
					asEBehaviours ActualBehaviour = asBEHAVE_CONSTRUCT;
					asIScriptFunction* Candidate = TypeInfo->GetBehaviourByIndex(
						Index, &ActualBehaviour);
					TemplateCallbackMatches += MatchesPointerTemplateCallback(
						Candidate,
						ActualBehaviour) ? 1 : 0;
				}
			}
			if (TypeInfo == nullptr
				|| TypeInfo->GetMethodCount() != static_cast<asUINT>(Surface.ExpectedMethodCount)
				|| TypeInfo->GetBehaviourCount()
					!= static_cast<asUINT>(Surface.ExpectedBehaviourCount + 1)
				|| TemplateCallbackMatches != 1)
			{
				OutReason = FString::Printf(
					TEXT("existing Foundation template '%hs' has an incomplete concrete surface: methods=%u expected=%d behaviours=%u expected=%d template-callbacks=%d"),
					Surface.BaseName,
					TypeInfo != nullptr ? TypeInfo->GetMethodCount() : 0u,
					Surface.ExpectedMethodCount,
					TypeInfo != nullptr ? TypeInfo->GetBehaviourCount() : 0u,
					Surface.ExpectedBehaviourCount + 1,
					TemplateCallbackMatches);
				return false;
			}
			for (int32 ExpectedIndex = 0; ExpectedIndex < Surface.ExpectedMethodCount; ++ExpectedIndex)
			{
				int32 MatchCount = 0;
				for (asUINT Index = 0; Index < TypeInfo->GetMethodCount(); ++Index)
				{
					MatchCount += MatchesPointerMethod(
						TypeInfo->GetMethodByIndex(Index), TypeInfo, Engine,
						Surface.ExpectedMethods[ExpectedIndex]) ? 1 : 0;
				}
				if (MatchCount != 1)
				{
					OutReason = FString::Printf(
						TEXT("existing Foundation template '%hs' has %d matches for method '%hs'"),
						Surface.BaseName,
						MatchCount,
						Surface.ExpectedMethods[ExpectedIndex].Name);
					return false;
				}
			}
			for (int32 ExpectedIndex = 0; ExpectedIndex < Surface.ExpectedBehaviourCount; ++ExpectedIndex)
			{
				int32 MatchCount = 0;
				for (asUINT Index = 0; Index < TypeInfo->GetBehaviourCount(); ++Index)
				{
					asEBehaviours Behaviour = asBEHAVE_CONSTRUCT;
					asIScriptFunction* Candidate = TypeInfo->GetBehaviourByIndex(Index, &Behaviour);
					MatchCount += MatchesPointerBehaviour(
						Candidate, Behaviour,
						TypeInfo, Engine, Surface.ExpectedBehaviours[ExpectedIndex]) ? 1 : 0;
				}
				if (MatchCount != 1)
				{
					OutReason = FString::Printf(
						TEXT("existing Foundation template '%hs' has an ambiguous or missing behaviour surface"),
						Surface.BaseName);
					return false;
				}
			}
			return true;
		}

		bool RevalidateExistingBindingPass()
		{
			static const FPointerMethodParameterExpectation RawAssignParameters[] = {
				{"TRawPtr<int>", asTM_INOUTREF | asTM_CONST}};
			static const FPointerMethodParameterExpectation RawEqualsParameters[] = {
				{"TRawPtr<int>", asTM_INOUTREF | asTM_CONST}};
			static const FPointerMethodExpectation RawMethods[] = {
				{"opAssign", "TRawPtr<int>", asTM_INOUTREF, RawAssignParameters, 1, false},
				{"IsValid", "bool", asTM_NONE, nullptr, 0, true},
				{"Reset", "void", asTM_NONE, nullptr, 0, false},
				{"opEquals", "bool", asTM_NONE, RawEqualsParameters, 1, true},
				{"opNotEquals", "bool", asTM_NONE, RawEqualsParameters, 1, true},
				{"Get", "int", asTM_INOUTREF, nullptr, 0, true}};
			static const FPointerMethodParameterExpectation SharedAssignParameters[] = {
				{"TSharedPtr<int>", asTM_INOUTREF | asTM_CONST}};
			static const FPointerMethodParameterExpectation SharedEqualsParameters[] = {
				{"TSharedPtr<int>", asTM_INOUTREF | asTM_CONST}};
			static const FPointerMethodParameterExpectation SharedEmplaceValueParameters[] = {
				{"int", asTM_INREF | asTM_CONST}};
			static const FPointerMethodExpectation SharedMethods[] = {
				{"opAssign", "TSharedPtr<int>", asTM_INOUTREF, SharedAssignParameters, 1, false},
				{"IsValid", "bool", asTM_NONE, nullptr, 0, true},
				{"Reset", "void", asTM_NONE, nullptr, 0, false},
				{"opEquals", "bool", asTM_NONE, SharedEqualsParameters, 1, true},
				{"Emplace", "void", asTM_NONE, nullptr, 0, false},
				{"Emplace", "void", asTM_NONE, SharedEmplaceValueParameters, 1, false},
				{"Get", "int", asTM_INOUTREF, nullptr, 0, false},
				{"GetRefCount", "int32", asTM_NONE, nullptr, 0, true},
				{"opNotEquals", "bool", asTM_NONE, SharedEqualsParameters, 1, true}};
			static const FPointerMethodParameterExpectation WeakAssignParameters[] = {
				{"TWeakPtr<int>", asTM_INOUTREF | asTM_CONST}};
			static const FPointerMethodExpectation WeakMethods[] = {
				{"opAssign", "TWeakPtr<int>", asTM_INOUTREF, WeakAssignParameters, 1, false},
				{"IsValid", "bool", asTM_NONE, nullptr, 0, true},
				{"IsExpired", "bool", asTM_NONE, nullptr, 0, true},
				{"Pin", "TSharedPtr<int>", asTM_NONE, nullptr, 0, true},
				{"Reset", "void", asTM_NONE, nullptr, 0, false}};
			static const FPointerMethodParameterExpectation UniqueTransferParameters[] = {
				{"TUniquePtr<int>", asTM_INOUTREF}};
			static const FPointerMethodParameterExpectation UniqueEmplaceValueParameters[] = {
				{"int", asTM_INREF | asTM_CONST}};
			static const FPointerMethodExpectation UniqueMethods[] = {
				{"IsValid", "bool", asTM_NONE, nullptr, 0, true},
				{"Emplace", "void", asTM_NONE, nullptr, 0, false},
				{"Emplace", "void", asTM_NONE, UniqueEmplaceValueParameters, 1, false},
				{"MoveAssignFrom", "void", asTM_NONE, UniqueTransferParameters, 1, false},
				{"Get", "int", asTM_INOUTREF, nullptr, 0, false},
				{"Reset", "void", asTM_NONE, nullptr, 0, false}};
			static const FPointerBehaviourExpectation RawBehaviours[] = {
				{asBEHAVE_CONSTRUCT, nullptr, asTM_NONE},
				{asBEHAVE_CONSTRUCT, "TRawPtr<int>", asTM_INOUTREF | asTM_CONST},
				{asBEHAVE_DESTRUCT, nullptr, asTM_NONE}};
			static const FPointerBehaviourExpectation SharedBehaviours[] = {
				{asBEHAVE_CONSTRUCT, nullptr, asTM_NONE},
				{asBEHAVE_CONSTRUCT, "TSharedPtr<int>", asTM_INOUTREF | asTM_CONST},
				{asBEHAVE_DESTRUCT, nullptr, asTM_NONE}};
			static const FPointerBehaviourExpectation WeakBehaviours[] = {
				{asBEHAVE_CONSTRUCT, nullptr, asTM_NONE},
				{asBEHAVE_CONSTRUCT, "TSharedPtr<int>", asTM_INOUTREF | asTM_CONST},
				{asBEHAVE_CONSTRUCT, "TWeakPtr<int>", asTM_INOUTREF | asTM_CONST},
				{asBEHAVE_DESTRUCT, nullptr, asTM_NONE}};
			static const FPointerBehaviourExpectation UniqueBehaviours[] = {
				{asBEHAVE_CONSTRUCT, nullptr, asTM_NONE},
				{asBEHAVE_DESTRUCT, nullptr, asTM_NONE}};
			static const FPointerTemplateSurface PointerSurfaces[] = {
				{"TRawPtr", "TRawPtr<int>", TEXT("Foundation.TRawPtr<int>.v1"),
					RawMethods, UE_ARRAY_COUNT(RawMethods), RawBehaviours, UE_ARRAY_COUNT(RawBehaviours)},
				{"TSharedPtr", "TSharedPtr<int>", TEXT("Foundation.TSharedPtr<int>.v1"),
					SharedMethods, UE_ARRAY_COUNT(SharedMethods), SharedBehaviours, UE_ARRAY_COUNT(SharedBehaviours)},
				{"TWeakPtr", "TWeakPtr<int>", TEXT("Foundation.TWeakPtr<int>.v1"),
					WeakMethods, UE_ARRAY_COUNT(WeakMethods), WeakBehaviours, UE_ARRAY_COUNT(WeakBehaviours)},
				{"TUniquePtr", "TUniquePtr<int>", TEXT("Foundation.TUniquePtr<int>.v1"),
					UniqueMethods, UE_ARRAY_COUNT(UniqueMethods), UniqueBehaviours, UE_ARRAY_COUNT(UniqueBehaviours)}};

		BeginBindingPass();
		TArray<FFoundationBindingCapability> PointerCapabilities;
		PointerCapabilities.Reserve(UE_ARRAY_COUNT(PointerSurfaces));
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(PointerSurfaces); ++Index)
		{
			const FPointerTemplateSurface& Surface = PointerSurfaces[Index];
			ObserveBindingPassKey(Surface.DependencyKey);
			FFoundationBindingCapability Capability = GPendingCapabilities.IsValidIndex(Index)
				? GPendingCapabilities[Index] : FFoundationBindingCapability();
			FString FailureReason;
			const bool bPreviouslyRegistered = Capability.bRegistered;
			const bool bSurfaceValid = bPreviouslyRegistered
				&& ValidateExistingPointerTemplate(Surface, FailureReason);
			if (!bSurfaceValid)
			{
				UE_LOG(LogAngelscriptAutoBindFoundationBindings, Warning,
					TEXT("Foundation existing-surface validation failed: type=%hs previouslyRegistered=%s reason=%s"),
					Surface.BaseName,
					bPreviouslyRegistered ? TEXT("true") : TEXT("false"),
					*FailureReason);
				Capability.DependencyKey = Surface.DependencyKey;
				Capability.bRegistered = false;
				Capability.bValueUsable = false;
				Capability.bNativeInvokeUsable = false;
				Capability.bScriptUsable = false;
				Capability.bScriptCallbackAvailable = false;
				Capability.RegisteredEpoch = 0;
				Capability.Reason = bPreviouslyRegistered
					? FailureReason : TEXT("Foundation pointer capability was not previously registered");
			}
			else
			{
				// The value/method callbacks are still the already-installed callbacks;
				// only their epoch lease is refreshed for the current Runtime pass.
				Capability.RegisteredEpoch = GetRuntimeEpoch();
				Capability.bValueUsable = Index != 0;
				Capability.bScriptUsable = Index != 0;
			}
			PointerCapabilities.Add(MoveTemp(Capability));
		}
		AppendBindingCapabilities(PointerCapabilities);
		AppendBindingCapabilities(VerifyExistingNativeDelegateBindings());
		AppendBindingCapabilities(VerifyExistingNativeAnyBindings());

		int32 RegisteredCount = 0;
		for (const FFoundationBindingCapability& Capability : GPendingCapabilities)
		{
			RegisteredCount += Capability.bRegistered ? 1 : 0;
		}
		if (RegisteredCount != GPendingCapabilities.Num())
		{
			InvalidateCommittedBindingSurface(TEXT("foundation-existing-surface-invalid"));
			ClearBindingPass();
			return false;
		}
		bPendingBindingPassValidated = HasExactExpectedBindingKeySet(GPendingBindingKeys)
			&& GPendingCapabilities.Num() == UE_ARRAY_COUNT(ExpectedBindingKeys);
		if (!bPendingBindingPassValidated)
		{
			InvalidateCommittedBindingSurface(TEXT("foundation-existing-key-set-invalid"));
			ClearBindingPass();
			return false;
		}
		return bPendingBindingPassValidated;
		}

		bool ValidateReflectedStructRuntimeMapping(
			const FReflectedStructTypeRegistrationRequest& Request,
			asIScriptEngine* Engine,
			asITypeInfo* TypeInfo,
			FTypeSnapshot& OutSnapshot,
			FString& OutReason)
		{
			OutSnapshot = FTypeSnapshot();
			if (Engine == nullptr || TypeInfo == nullptr)
			{
				OutReason = TEXT("reflected struct registration has no Runtime type info");
				return false;
			}

			const char* RuntimeName = TypeInfo->GetName();
			if (RuntimeName == nullptr || Request.ScriptName != UTF8_TO_TCHAR(RuntimeName))
			{
				OutReason = FString::Printf(
					TEXT("reflected struct registration type name did not round-trip for '%s'"),
					*Request.ScriptName);
				return false;
			}

			const int32 ExpectedSize = Request.ScriptStruct->GetCppStructOps() != nullptr
				? Request.ScriptStruct->GetCppStructOps()->GetSize()
				: Request.ScriptStruct->GetPropertiesSize();
			if (ExpectedSize <= 0 || TypeInfo->GetSize() != ExpectedSize)
			{
				OutReason = FString::Printf(
					TEXT("reflected struct registration size mismatch for '%s' (Runtime=%d reflection=%d)"),
					*Request.ScriptName, TypeInfo->GetSize(), ExpectedSize);
				return false;
			}
			if (TypeInfo->GetUserData() != Request.ScriptStruct)
			{
				OutReason = FString::Printf(
					TEXT("reflected struct registration user-data does not identify '%s'"),
					*Request.ScriptName);
				return false;
			}

			const int32 TypeId = TypeInfo->GetTypeId();
			FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(TypeId);
			if (!Usage.Type.IsValid() || Usage.ScriptClass != TypeInfo
				|| Usage.ScriptClass->GetUserData() != Request.ScriptStruct
				|| Usage.GetUnrealStruct() != Request.ScriptStruct)
			{
				OutReason = FString::Printf(
					TEXT("reflected struct registration could not map Runtime type '%s' back to its UScriptStruct"),
					*Request.ScriptName);
				return false;
			}

			if (!ResolveTypeByDeclaration(Request.ScriptName, OutSnapshot)
				|| OutSnapshot.Status != EFoundationQueryStatus::Ready
				|| !OutSnapshot.Token.IsValid()
				|| OutSnapshot.CanonicalDeclaration != Request.ScriptName
				|| OutSnapshot.TypeId != TypeId
				|| OutSnapshot.ValueSize != ExpectedSize
				|| !OutSnapshot.bHasUserData)
			{
				OutReason = FString::Printf(
					TEXT("reflected struct registration snapshot did not round-trip for '%s'"),
					*Request.ScriptName);
				return false;
			}
			return true;
		}

		bool ResolveMetaToken(SDK::FObjectType* Meta, FTypeToken& OutToken, FString& OutError)
		{
			OutToken = FTypeToken();
			OutError.Reset();
			if (Meta == nullptr || Meta->GetSubTypeCount() != 1)
			{
				OutError = TEXT("Foundation pointer templates require exactly one subtype");
				return false;
			}
			FTypeSnapshot Type;
			if (!ResolveTypeById(Meta->GetSubTypeId(0), Type) || !Type.Token.IsValid())
			{
				OutError = TEXT("Foundation pointer subtype is not a current Runtime type");
				return false;
			}
			UClass* Class = nullptr;
			if (TryGetUClass(Type.Token, Class) && Class != nullptr)
			{
				OutError = TEXT("Foundation pointer templates reject UObject subtypes");
				return false;
			}
			if (!HasCurrentPointerSubtypeOperations(Type.Token))
			{
				OutError = TEXT("Foundation pointer subtype has no current value operations");
				return false;
			}
			OutToken = Type.Token;
			return true;
		}

		bool ResolveMetaToken(SDK::FObjectType* Meta, FTypeToken& OutToken)
		{
			FString Error;
			return ResolveMetaToken(Meta, OutToken, Error);
		}

		/**
		 * Per-template-instantiation identity cache stored in plainUserData,
		 * following the Runtime container-binder pattern. Records are
		 * engine-lifetime and never freed; an epoch mismatch lazily rebuilds the
		 * record through the full validation path. Off-thread queries fail
		 * closed because GetRuntimeEpochLow() returns 0 there.
		 */
		struct FPointerTemplateInfo
		{
			int32 SubTypeId = -1;
			uint32 Epoch = 0;
		};

		const FPointerTemplateInfo* ResolveTemplateInfo(SDK::FObjectType* Meta)
		{
			if (Meta == nullptr)
			{
				return nullptr;
			}
			const uint32 CurrentEpoch = GetRuntimeEpochLow();
			FPointerTemplateInfo* Info =
				reinterpret_cast<FPointerTemplateInfo*>(Meta->plainUserData);
			if (Info != nullptr && Info->Epoch != 0 && Info->Epoch == CurrentEpoch)
			{
				return Info;
			}
			FTypeToken Token;
			if (!ResolveMetaToken(Meta, Token))
			{
				return nullptr;
			}
			// A replaced record is deliberately leaked; see FPointerTemplateInfo.
			Info = new FPointerTemplateInfo{Token.TypeId, Token.Epoch};
			Meta->plainUserData = reinterpret_cast<asPWORD>(Info);
			return Info;
		}

		bool ResolveCachedTemplateToken(SDK::FObjectType* Meta, FTypeToken& OutToken)
		{
			const FPointerTemplateInfo* Info = ResolveTemplateInfo(Meta);
			if (Info == nullptr)
			{
				OutToken = FTypeToken();
				return false;
			}
			OutToken = FTypeToken{Info->SubTypeId, Info->Epoch};
			return true;
		}

		void SetTemplateError(asCString* ErrorMessage, const FString& Error)
		{
			if (ErrorMessage != nullptr)
			{
				*ErrorMessage = TCHAR_TO_UTF8(*Error);
			}
		}

		void* ThrowInvalidPointerReference(const ANSICHAR* Message)
		{
			FAngelscriptManager::Throw(Message);
			return nullptr;
		}
	}

	bool FFoundationPointerBinds::ValidateTemplate(asITypeInfo* TemplateType, asCString* ErrorMessage)
	{
		if (TemplateType == nullptr)
		{
			SetTemplateError(ErrorMessage, TEXT("Foundation pointer template metadata is null"));
			return false;
		}
		FTypeToken Token;
		FString Error;
		const bool bValid = ResolveMetaToken(static_cast<SDK::FObjectType*>(TemplateType), Token, Error);
		if (!bValid)
		{
			SetTemplateError(ErrorMessage, Error);
			return false;
		}
		// Full validation runs once here; the thunks then read the cached record.
		SDK::FObjectType* Meta = static_cast<SDK::FObjectType*>(TemplateType);
		Meta->plainUserData = reinterpret_cast<asPWORD>(
			new FPointerTemplateInfo{Token.TypeId, Token.Epoch});
		return true;
	}

	bool FFoundationPointerBinds::ResolveTemplateToken(SDK::FObjectType* Meta, FTypeToken& OutToken)
	{
		return ResolveCachedTemplateToken(Meta, OutToken);
	}

	void FFoundationPointerBinds::ConstructRaw(FScriptBorrowedPointer& Value, SDK::FObjectType* Meta)
	{
		new (&Value) FScriptBorrowedPointer();
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token))
		{
			InitializeBorrowedPointer(Value, Token);
		}
	}

	void FFoundationPointerBinds::CopyConstructRaw(
		FScriptBorrowedPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptBorrowedPointer& Other)
	{
		new (&Value) FScriptBorrowedPointer(Other);
		FTypeToken Token;
		if (!ResolveTemplateToken(Meta, Token) || Value.GetTypeToken() != Token)
		{
			Value.Reset();
		}
	}

	void FFoundationPointerBinds::DestructRaw(FScriptBorrowedPointer& Value, SDK::FObjectType*)
	{
		Value.~FScriptBorrowedPointer();
	}

	FScriptBorrowedPointer& FFoundationPointerBinds::AssignRaw(
		FScriptBorrowedPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptBorrowedPointer& Other)
	{
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token && Other.GetTypeToken() == Token)
		{
			Value = Other;
		}
		return Value;
	}

	bool FFoundationPointerBinds::IsValidRaw(const FScriptBorrowedPointer& Value, SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		return ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token && Value.IsValid();
	}

	void FFoundationPointerBinds::ResetRaw(FScriptBorrowedPointer& Value, SDK::FObjectType*)
	{
		Value.Reset();
	}

	bool FFoundationPointerBinds::EqualsRaw(
		const FScriptBorrowedPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptBorrowedPointer& Other)
	{
		FTypeToken Token;
		return ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token
			&& Other.GetTypeToken() == Token && Value.Equals(Other);
	}

	bool FFoundationPointerBinds::NotEqualsRaw(
		const FScriptBorrowedPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptBorrowedPointer& Other)
	{
		return !EqualsRaw(Value, Meta, Other);
	}

	void* FFoundationPointerBinds::GetRaw(const FScriptBorrowedPointer& Value, SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		if (!ResolveTemplateToken(Meta, Token) || Value.GetTypeToken() != Token || !Value.IsValid())
		{
			return ThrowInvalidPointerReference(
				"TRawPtr<T>::Get() called on an invalid, stale, or mismatched pointer");
		}
		return Value.GetAddress();
	}

	void FFoundationPointerBinds::ConstructShared(FScriptSharedPointer& Value, SDK::FObjectType* Meta)
	{
		new (&Value) FScriptSharedPointer();
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token))
		{
			InitializeSharedPointer(Value, Token);
		}
	}

	void FFoundationPointerBinds::CopyConstructShared(
		FScriptSharedPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptSharedPointer& Other)
	{
		new (&Value) FScriptSharedPointer(Other);
		FTypeToken Token;
		if (!ResolveTemplateToken(Meta, Token) || Value.GetTypeToken() != Token)
		{
			Value.Reset();
		}
	}

	void FFoundationPointerBinds::DestructShared(FScriptSharedPointer& Value, SDK::FObjectType*)
	{
		Value.~FScriptSharedPointer();
	}

	FScriptSharedPointer& FFoundationPointerBinds::AssignShared(
		FScriptSharedPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptSharedPointer& Other)
	{
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token && Other.GetTypeToken() == Token)
		{
			Value.Assign(Other);
		}
		return Value;
	}

	bool FFoundationPointerBinds::IsValidShared(const FScriptSharedPointer& Value, SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		return ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token && Value.IsValid();
	}

	void FFoundationPointerBinds::ResetShared(FScriptSharedPointer& Value, SDK::FObjectType*)
	{
		Value.Reset();
	}

	bool FFoundationPointerBinds::EqualsShared(
		const FScriptSharedPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptSharedPointer& Other)
	{
		FTypeToken Token;
		return ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token
			&& Other.GetTypeToken() == Token && Value.Equals(Other);
	}

	bool FFoundationPointerBinds::NotEqualsShared(
		const FScriptSharedPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptSharedPointer& Other)
	{
		return !EqualsShared(Value, Meta, Other);
	}

	void FFoundationPointerBinds::EmplaceShared(FScriptSharedPointer& Value, SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token)
		{
			Value.Emplace();
		}
	}

	void FFoundationPointerBinds::EmplaceSharedCopy(
		FScriptSharedPointer& Value,
		SDK::FObjectType* Meta,
		void* Source)
	{
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token)
		{
			Value.EmplaceCopy(Source);
		}
	}

	void* FFoundationPointerBinds::GetShared(FScriptSharedPointer& Value, SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		if (!ResolveTemplateToken(Meta, Token) || Value.GetTypeToken() != Token || !Value.IsValid())
		{
			return ThrowInvalidPointerReference(
				"TSharedPtr<T>::Get() called on an invalid, stale, or mismatched pointer");
		}
		return Value.GetAddress();
	}

	int32 FFoundationPointerBinds::GetSharedRefCount(
		const FScriptSharedPointer& Value,
		SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		return ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token
			? Value.GetRefCount() : 0;
	}

	void FFoundationPointerBinds::ConstructWeak(FScriptWeakPointer& Value, SDK::FObjectType* Meta)
	{
		new (&Value) FScriptWeakPointer();
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token))
		{
			InitializeWeakPointer(Value, Token);
		}
	}

	void FFoundationPointerBinds::ConstructWeakFromShared(
		FScriptWeakPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptSharedPointer& Shared)
	{
		new (&Value) FScriptWeakPointer();
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token) && Shared.GetTypeToken() == Token)
		{
			Value = FScriptWeakPointer::FromShared(Shared);
		}
	}

	void FFoundationPointerBinds::CopyConstructWeak(
		FScriptWeakPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptWeakPointer& Other)
	{
		new (&Value) FScriptWeakPointer(Other);
		FTypeToken Token;
		if (!ResolveTemplateToken(Meta, Token) || Value.GetTypeToken() != Token)
		{
			Value.Reset();
		}
	}

	void FFoundationPointerBinds::DestructWeak(FScriptWeakPointer& Value, SDK::FObjectType*)
	{
		Value.~FScriptWeakPointer();
	}

	FScriptWeakPointer& FFoundationPointerBinds::AssignWeak(
		FScriptWeakPointer& Value,
		SDK::FObjectType* Meta,
		const FScriptWeakPointer& Other)
	{
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token
			&& Other.GetTypeToken() == Token)
		{
			Value = Other;
		}
		return Value;
	}

	bool FFoundationPointerBinds::IsValidWeak(const FScriptWeakPointer& Value, SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		return ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token
			&& Value.IsValid();
	}

	bool FFoundationPointerBinds::IsExpiredWeak(const FScriptWeakPointer& Value, SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		return ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token
			&& Value.IsExpired();
	}

	FScriptSharedPointer FFoundationPointerBinds::PinWeak(
		const FScriptWeakPointer& Value,
		SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		if (!ResolveTemplateToken(Meta, Token) || Value.GetTypeToken() != Token)
		{
			FAngelscriptManager::Throw(
				"TWeakPtr<T>::Pin() called on an invalid or mismatched pointer");
			return FScriptSharedPointer();
		}
		const EScriptPointerState State = Value.GetState();
		if (State == EScriptPointerState::Empty || State == EScriptPointerState::Stale
			|| State == EScriptPointerState::OffThread)
		{
			FAngelscriptManager::Throw(
				"TWeakPtr<T>::Pin() called on an invalid or stale pointer");
			return FScriptSharedPointer();
		}
		return Value.Pin();
	}

	void FFoundationPointerBinds::ResetWeak(FScriptWeakPointer& Value, SDK::FObjectType*)
	{
		Value.Reset();
	}

	void FFoundationPointerBinds::ConstructUnique(FScriptUniquePointer& Value, SDK::FObjectType* Meta)
	{
		new (&Value) FScriptUniquePointer();
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token))
		{
			InitializeUniquePointer(Value, Token);
		}
	}

	void FFoundationPointerBinds::DestructUnique(FScriptUniquePointer& Value, SDK::FObjectType*)
	{
		Value.~FScriptUniquePointer();
	}

	bool FFoundationPointerBinds::IsValidUnique(const FScriptUniquePointer& Value, SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		return ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token
			&& Value.IsValid();
	}

	void FFoundationPointerBinds::EmplaceUnique(FScriptUniquePointer& Value, SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token)
		{
			Value.Emplace();
		}
	}

	void FFoundationPointerBinds::EmplaceUniqueCopy(
		FScriptUniquePointer& Value,
		SDK::FObjectType* Meta,
		void* Source)
	{
		FTypeToken Token;
		if (ResolveTemplateToken(Meta, Token) && Value.GetTypeToken() == Token)
		{
			Value.EmplaceCopy(Source);
		}
	}

	void FFoundationPointerBinds::MoveAssignUnique(
		FScriptUniquePointer& Value,
		SDK::FObjectType* Meta,
		FScriptUniquePointer& Other)
	{
		FTypeToken Token;
		if (!ResolveTemplateToken(Meta, Token) || Value.GetTypeToken() != Token
			|| Other.GetTypeToken() != Token || !Value.MoveAssignFrom(Other))
		{
			FAngelscriptManager::Throw(
				"TUniquePtr<T>::MoveAssignFrom() rejected a self, stale, or mismatched pointer");
		}
	}

	void* FFoundationPointerBinds::GetUnique(FScriptUniquePointer& Value, SDK::FObjectType* Meta)
	{
		FTypeToken Token;
		if (!ResolveTemplateToken(Meta, Token) || Value.GetTypeToken() != Token
			|| !Value.IsValid())
		{
			return ThrowInvalidPointerReference(
				"TUniquePtr<T>::Get() called on an invalid, stale, or mismatched pointer");
		}
		return Value.GetAddress();
	}

	void FFoundationPointerBinds::ResetUnique(FScriptUniquePointer& Value, SDK::FObjectType*)
	{
		Value.Reset();
	}

	void ConfigureBindingEnabled(bool bEnabled)
	{
		if (!IsInGameThread() || GRegistrationState != ERegistrationState::NotAttempted)
		{
			return;
		}
		GBindingEnabled = bEnabled;
	}

	bool IsBindingEnabled()
	{
		return GBindingEnabled;
	}

	bool RegisterReflectedStructType(
		const FReflectedStructTypeRegistrationRequest& Request,
		uint64 Epoch,
		FReflectedStructTypeRegistrationResult& OutResult)
	{
		OutResult = FReflectedStructTypeRegistrationResult();
		if (!IsInGameThread())
		{
			OutResult.Reason = TEXT("reflected struct registration requires the game thread");
			return false;
		}
		if (Epoch == 0 || Epoch != GetRuntimeEpoch())
		{
			OutResult.Reason = TEXT("reflected struct registration received a stale Runtime epoch");
			return false;
		}
		if (!GBindingEnabled)
		{
			OutResult.Reason = TEXT("reflected struct registration is disabled by configuration");
			return false;
		}
		if (!GetFoundationHealth().bBootstrapLoaded
			|| !GetFoundationHealth().bContractAccepted
			|| !GetFoundationHealth().bRegistersBindings)
		{
			OutResult.Reason = TEXT("reflected struct registration requires the Foundation bootstrap contract");
			return false;
		}
		if (!FAngelscriptManager::IsInitialized()
			|| !FAngelscriptManager::CanUseGameThreadData())
		{
			OutResult.Reason = TEXT("reflected struct registration requires an initialized Runtime manager");
			return false;
		}
		if (Request.ScriptName.IsEmpty())
		{
			OutResult.Reason = TEXT("reflected struct registration requires a script name");
			return false;
		}
		if (Request.ScriptStruct == nullptr
			|| !Request.ScriptStruct->IsValidLowLevelFast()
			|| Request.ScriptStruct->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed)
			|| Request.ScriptStruct->GetFName().IsNone())
		{
			OutResult.Reason = TEXT("reflected struct registration requires a live UScriptStruct");
			return false;
		}
		const int32 ExpectedSize = Request.ScriptStruct->GetCppStructOps() != nullptr
			? Request.ScriptStruct->GetCppStructOps()->GetSize()
			: Request.ScriptStruct->GetPropertiesSize();
		if (ExpectedSize <= 0)
		{
			OutResult.Reason = FString::Printf(
				TEXT("reflected struct registration rejects zero-sized UScriptStruct '%s'"),
				*Request.ScriptName);
			return false;
		}
		const bool bReflectionIsPOD =
			(Request.ScriptStruct->StructFlags & STRUCT_IsPlainOldData) != 0;
		if (Request.bReflectionIsPOD != bReflectionIsPOD)
		{
			OutResult.Reason = FString::Printf(
				TEXT("reflected struct registration POD fact disagrees with reflection for '%s'"),
				*Request.ScriptName);
			return false;
		}

		FAngelscriptManager& Manager = FAngelscriptManager::Get();
		asIScriptEngine* Engine = Manager.GetScriptEngine();
		if (Engine == nullptr)
		{
			OutResult.Reason = TEXT("reflected struct registration requires the Runtime engine");
			return false;
		}

		TSharedPtr<FAngelscriptType> GenericStructType = FAngelscriptType::GetScriptStruct();
		if (!GenericStructType.IsValid())
		{
			OutResult.Reason = TEXT("reflected struct registration requires the generic Runtime struct type");
			return false;
		}

		FTCHARToUTF8 ScriptNameUtf8(*Request.ScriptName);
		asITypeInfo* ExistingTypeInfo = Engine->GetTypeInfoByName(ScriptNameUtf8.Get());
		TSharedPtr<FAngelscriptType> ExistingDataType = FAngelscriptType::GetByData(
			static_cast<void*>(Request.ScriptStruct));
		TSharedPtr<FAngelscriptType> ExistingAliasType =
			FAngelscriptType::GetByAngelscriptTypeName(Request.ScriptName);

		// Everything above this point is a read-only preflight. Existing aliases
		// are accepted only when they point at the requested reflected struct or
		// the generic struct type used by the bind-database path.
		if (ExistingAliasType.IsValid()
			&& ExistingAliasType != GenericStructType
			&& ExistingAliasType != ExistingDataType
			&& ExistingAliasType->GetData() != Request.ScriptStruct)
		{
			OutResult.Reason = FString::Printf(
				TEXT("reflected struct registration found an alias conflict for '%s'"),
				*Request.ScriptName);
			return false;
		}
		if (ExistingDataType.IsValid()
			&& ExistingDataType->GetData() != Request.ScriptStruct)
		{
			OutResult.Reason = FString::Printf(
				TEXT("reflected struct registration found an invalid data mapping for '%s'"),
				*Request.ScriptName);
			return false;
		}
		if (ExistingDataType.IsValid()
			&& ExistingDataType->GetUnrealStruct(FAngelscriptTypeUsage::DefaultUsage)
				!= Request.ScriptStruct)
		{
			OutResult.Reason = FString::Printf(
				TEXT("reflected struct registration data mapping does not resolve to '%s'"),
				*Request.ScriptName);
			return false;
		}
		if (ExistingDataType.IsValid()
			&& ExistingDataType->GetAngelscriptTypeName() != Request.ScriptName)
		{
			OutResult.Reason = FString::Printf(
				TEXT("reflected struct registration data mapping has a different script name for '%s'"),
				*Request.ScriptName);
			return false;
		}
		if (ExistingTypeInfo != nullptr)
		{
			// A pre-existing VM type is safe to reuse only when its native userdata,
			// value size, type usage, and Foundation alias are all already coherent.
			// No Runtime unregister exists, so do not repair a partially-owned type.
			if (!ExistingAliasType.IsValid())
			{
				OutResult.Reason = FString::Printf(
					TEXT("reflected struct registration cannot verify alias ownership for existing type '%s'"),
					*Request.ScriptName);
				return false;
			}
			if (!ValidateReflectedStructRuntimeMapping(
				Request, Engine, ExistingTypeInfo, OutResult.Type, OutResult.Reason))
			{
				return false;
			}
			OutResult.bRegistered = true;
			OutResult.Reason = TEXT("reflected struct type already registered and verified");
			return true;
		}
		if (ExistingDataType.IsValid() || ExistingAliasType.IsValid())
		{
			OutResult.Reason = FString::Printf(
				TEXT("reflected struct registration found a stale type alias for '%s'"),
				*Request.ScriptName);
			return false;
		}

		FBindFlags Flags;
		Flags.bPOD = bReflectionIsPOD;
		FAngelscriptBinds Binds = FAngelscriptBinds::ValueClass(
			Request.ScriptName, Request.ScriptStruct, Flags);
		asITypeInfo* TypeInfo = Binds.GetTypeInfo();
		if (TypeInfo == nullptr)
		{
			OutResult.Reason = FString::Printf(
				TEXT("reflected struct registration ValueClass returned no type info for '%s'"),
				*Request.ScriptName);
			return false;
		}

		// This is the deliberate cross-path bridge: the Runtime's generic struct
		// type reads the reflected struct from ScriptClass user data, while the
		// bind database may not have a private FUStructType for this struct.
		Binds.SetTypeUserData(Request.ScriptStruct);
		FAngelscriptType::RegisterAlias(Request.ScriptName, GenericStructType.ToSharedRef());

		if (!ValidateReflectedStructRuntimeMapping(
			Request, Engine, TypeInfo, OutResult.Type, OutResult.Reason))
		{
			return false;
		}
		OutResult.bRegistered = true;
		OutResult.Reason = TEXT("reflected struct type registered and verified");
		return true;
	}

	bool IsBindingPassPending()
	{
		return IsInGameThread() && bPendingBindingPass;
	}

	const TArray<FFoundationBindingCapability>& GetBindingCapabilities()
	{
		if (!IsInGameThread())
		{
			return GEmptyCapabilities;
		}
		GEpochAwareCapabilities = MakeEpochAwareCapabilitySnapshot(GetRuntimeEpoch());
		return GEpochAwareCapabilities;
	}

	void AppendBindingCapabilities(
		const TArray<FFoundationBindingCapability>& Capabilities)
	{
		if (!IsInGameThread() || !bPendingBindingPass)
		{
			return;
		}
		bool bCapabilityFailure = false;
		for (const FFoundationBindingCapability& Capability : Capabilities)
		{
			const int32 ExistingIndex = GPendingCapabilities.IndexOfByPredicate(
				[&Capability](const FFoundationBindingCapability& Existing)
				{
					return Existing.DependencyKey == Capability.DependencyKey;
				});
			if (ExistingIndex != INDEX_NONE)
			{
				if (GPendingBindingKeys.Contains(Capability.DependencyKey)
					&& !AreBindingPassResultsEquivalent(GPendingCapabilities[ExistingIndex], Capability))
				{
					bPendingBindingConflict = true;
				}
				// A binding pass is authoritative for every capability it reports.
				// Replace the previous record so an old success cannot mask a new
				// collision or method-surface failure.
				GPendingCapabilities[ExistingIndex] = Capability;
			}
			else
			{
				GPendingCapabilities.Add(Capability);
			}
			ObserveBindingPassKey(Capability.DependencyKey);
			bCapabilityFailure |= !IsBindingCapabilityPassSuccessful(Capability);
		}
		// Late families (Any/delegates) are appended after the pointer bootstrap
		// pass.  Their surface result still participates in the single Foundation
		// state; an owner-proof type with an incomplete method surface is partial,
		// not a successful registration.
	}

	bool FinalizeBindingPassEpoch(uint64 Epoch)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (Epoch == 0 || Epoch != GetRuntimeEpoch())
		{
			UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
				TEXT("Foundation binding pass finalize rejected invalid thread or epoch: requested=%llu current=%llu"),
			Epoch, GetRuntimeEpoch());
			if (bPendingBindingPass)
			{
				ClearBindingPass();
			}
			return false;
		}
		if (!bPendingBindingPass || GPendingBindingKeys.IsEmpty())
		{
			UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
				TEXT("Foundation binding pass finalize rejected because no pending pass exists"));
			return false;
		}
		const void* CurrentEngine = GetCurrentScriptEngineIdentity();
		if (CurrentEngine == nullptr || CurrentEngine != GPendingBindingEngine
			|| Epoch != GPendingBindingEpoch)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
				TEXT("Foundation binding pass finalize rejected an engine identity mismatch"));
			ClearBindingPass();
			return false;
		}
		if (bPendingBindingConflict)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
				TEXT("Foundation binding pass finalize rejected conflicting duplicate capability results"));
			ClearBindingPass();
			return false;
		}
		if (GPendingBindingKeys.Num() != UE_ARRAY_COUNT(ExpectedBindingKeys))
		{
			UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
				TEXT("Foundation binding pass finalize rejected an incomplete observed key set: observed=%d expected=%d"),
				GPendingBindingKeys.Num(), static_cast<int32>(UE_ARRAY_COUNT(ExpectedBindingKeys)));
			ClearBindingPass();
			return false;
		}
		for (const TCHAR* ExpectedKey : ExpectedBindingKeys)
		{
			if (!GPendingBindingKeys.ContainsByPredicate(
				[ExpectedKey](const FString& ObservedKey)
				{
					return ObservedKey == ExpectedKey;
				}))
			{
				UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
					TEXT("Foundation binding pass finalize rejected missing expected key %s"), ExpectedKey);
				ClearBindingPass();
				return false;
			}
		}
		for (const FString& ObservedKey : GPendingBindingKeys)
		{
			if (!IsExpectedBindingKey(ObservedKey))
			{
				UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
					TEXT("Foundation binding pass finalize rejected unexpected key %s"), *ObservedKey);
				ClearBindingPass();
				return false;
			}
		}

		// Preflight every key before mutating any committed record. A partial or
		// failed pass remains invisible and cannot be promoted by a later query.
		for (const FString& Key : GPendingBindingKeys)
		{
			const FFoundationBindingCapability* Capability = GPendingCapabilities.FindByPredicate(
				[&Key](const FFoundationBindingCapability& Candidate)
				{
					return Candidate.DependencyKey == Key;
				});
			if (Capability == nullptr || !IsBindingCapabilityPassSuccessful(*Capability))
			{
				UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
					TEXT("Foundation binding pass finalize rejected capability %s: registered=%s value-usable=%s reason=%s"),
					*Key,
					Capability != nullptr && Capability->bRegistered ? TEXT("true") : TEXT("false"),
					Capability != nullptr && Capability->bValueUsable ? TEXT("true") : TEXT("false"),
					Capability != nullptr ? *Capability->Reason : TEXT("missing-capability"));
				ClearBindingPass();
				return false;
			}
		}

		for (const FString& Key : GPendingBindingKeys)
		{
			FFoundationBindingCapability* Capability = GPendingCapabilities.FindByPredicate(
				[&Key](FFoundationBindingCapability& Candidate)
				{
					return Candidate.DependencyKey == Key;
				});
			if (Capability != nullptr)
			{
				Capability->RegisteredEpoch = Epoch;
			}
		}
		GCapabilities = MoveTemp(GPendingCapabilities);
		const void* FinalizedEngine = GPendingBindingEngine;
		GRegistrationState = ERegistrationState::Registered;
		CommitNativeDelegateBindingEpoch(Epoch);
		ClearBindingPass();
		GFinalizedBindingEngine = FinalizedEngine;
		return true;
	}

#if WITH_DEV_AUTOMATION_TESTS
	bool BeginBindingPassForTest()
	{
		if (!IsInGameThread() || !GBindingEnabled || bPendingBindingPass)
		{
			return false;
		}
		BeginBindingPass();
		return GPendingBindingEngine != nullptr;
	}

	TArray<FFoundationBindingCapability> GetBindingCapabilitiesForTestEpoch(uint64 SyntheticEpoch)
	{
		if (!IsInGameThread())
		{
			return TArray<FFoundationBindingCapability>();
		}
		return MakeEpochAwareCapabilitySnapshot(SyntheticEpoch);
	}
#endif

	bool RegisterBindings()
	{
		bool bReuseExistingEnginePass = false;
		if (bPendingBindingPass)
		{
			const bool bFreshValidatedPhysicalPass = bPendingBindingPassValidated
				&& GRegistrationState == ERegistrationState::NotAttempted
				&& bPhysicalRegistrationAttempted
				&& GetCurrentScriptEngineIdentity() == GPendingBindingEngine
				&& GetRuntimeEpoch() == GPendingBindingEpoch;
			if (bFreshValidatedPhysicalPass)
			{
				// The first PreCompile pass has physically registered the complete
				// surface but has not yet committed its transactional capability
				// ledger. Revalidating it against GCapabilities would incorrectly
				// observe an empty committed snapshot and reject the valid first pass.
				// Adapter still owns the required immediate finalization step.
				return true;
			}
			// Same-engine nested callers must still observe the immutable Runtime
			// surface again.  A cached capability vector cannot prove that no later
			// registration changed a method/behavior after the first observation.
			ClearBindingPass();
		}
		const void* CurrentEngine = GetCurrentScriptEngineIdentity();
		if (bCommittedBindingSurfaceInvalidated)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
				TEXT("Foundation binding registration rejected after existing-surface invalidation"));
			return false;
		}
		if (bPhysicalRegistrationAttempted)
		{
			if (CurrentEngine == nullptr || CurrentEngine != GPhysicalRegistrationEngine)
			{
				UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
					TEXT("Foundation binding registration rejected engine rebind after physical registration"));
				return false;
			}
			// A previous failure may not have a committed capability ledger, but it
			// can still have partially registered immutable types. Only observe the
			// same engine from this point onward; never call ValueClass again.
			bReuseExistingEnginePass = true;
		}
		if (GRegistrationState == ERegistrationState::Registered)
		{
			if (!IsInGameThread())
			{
				return false;
			}
			CurrentEngine = GetCurrentScriptEngineIdentity();
			const bool bSameFinalizedEngine = !bPendingBindingPass
				&& CurrentEngine != nullptr
				&& CurrentEngine == GFinalizedBindingEngine;
			if (bSameFinalizedEngine)
			{
				// The value types are already present in this engine. Re-open a
				// complete observation pass so a new Runtime epoch can be finalized
				// by the removable PreCompile callback.
				bReuseExistingEnginePass = true;
			}
			else if (!bReuseExistingEnginePass)
			{
				UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
					TEXT("Foundation binding registration rejected engine rebind: foundation-engine-rebind-unsupported"));
				return false;
			}
		}
		if (!bReuseExistingEnginePass
			&& (GRegistrationState == ERegistrationState::Failed
				|| GRegistrationState == ERegistrationState::Partial))
		{
			return false;
		}
		if (!IsInGameThread() || !GBindingEnabled || !GetFoundationHealth().bBootstrapLoaded
			|| !GetFoundationHealth().bContractAccepted || !GetFoundationHealth().bRegistersBindings)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationBindings, Verbose,
				TEXT("Foundation pointer registration rejected by bootstrap/config gate"));
			return false;
		}
		if (bReuseExistingEnginePass)
		{
			// Re-entry on the finalized engine is a verification/epoch-refresh
			// operation.  Re-running ValueClass (especially a template declaration)
			// is not idempotent in the Runtime SDK and can assert while looking up
			// the already-registered type.  The verifier keeps the existing callback
			// surface intact, copies its capability state into this epoch, and leaves
			// the pass pending for the normal finalization gate below the Adapter.
			return RevalidateExistingBindingPass();
		}
		BeginBindingPass();
		bPhysicalRegistrationAttempted = true;
		GPhysicalRegistrationEngine = GetCurrentScriptEngineIdentity();
		ObserveBindingPassKey(TEXT("Foundation.TRawPtr<int>.v1"));
		ObserveBindingPassKey(TEXT("Foundation.TSharedPtr<int>.v1"));
		ObserveBindingPassKey(TEXT("Foundation.TWeakPtr<int>.v1"));
		ObserveBindingPassKey(TEXT("Foundation.TUniquePtr<int>.v1"));
		FBindFlags Flags;
		Flags.bTemplate = true;
		Flags.TemplateType = "<T>";
		Flags.Alignment = alignof(FScriptBorrowedPointer);
		Flags.ExtraFlags |= asOBJ_APP_CLASS_CDAK;
		auto Raw = FAngelscriptBinds::ValueClass(
			"TRawPtr<class T>", sizeof(FScriptBorrowedPointer), Flags);
		if (Raw.GetTypeInfo() == nullptr)
		{
			MarkCapabilityFailure(0,
				TEXT("Raw pointer registration failed: ValueClass returned no type info; VM generic fallback unavailable."));
		}
		else
		{
		MarkCapabilityRegistered(0, false);
		Raw.Constructor("void f()", FUNC_NOJIT(FFoundationPointerBinds::ConstructRaw));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Raw.Constructor("void f(const TRawPtr<T>& Other)", FUNC_NOJIT(FFoundationPointerBinds::CopyConstructRaw));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Raw.Destructor("void f()", FUNC_NOJIT(FFoundationPointerBinds::DestructRaw));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Raw.TemplateCallback("bool f(int&in Type, int&out ErrorMessage)",
			[](asITypeInfo* TemplateType, asCString* ErrorMessage) -> bool
			{
				return FFoundationPointerBinds::ValidateTemplate(TemplateType, ErrorMessage);
			});
		Raw.Method("TRawPtr<T>& opAssign(const TRawPtr<T>& Other)", FUNC_NOJIT(FFoundationPointerBinds::AssignRaw));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Raw.Method("bool IsValid() const no_discard", FUNC_NOJIT(FFoundationPointerBinds::IsValidRaw));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Raw.Method("void Reset()", FUNC_NOJIT(FFoundationPointerBinds::ResetRaw));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Raw.Method("bool opEquals(const TRawPtr<T>& Other) const", FUNC_NOJIT(FFoundationPointerBinds::EqualsRaw));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Raw.Method("bool opNotEquals(const TRawPtr<T>& Other) const", FUNC_NOJIT(FFoundationPointerBinds::NotEqualsRaw));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Raw.Method("T& Get() const no_discard", FUNC_NOJIT(FFoundationPointerBinds::GetRaw));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		}

		Flags.Alignment = alignof(FScriptSharedPointer);
		auto Shared = FAngelscriptBinds::ValueClass(
			"TSharedPtr<class T>", sizeof(FScriptSharedPointer), Flags);
		if (Shared.GetTypeInfo() == nullptr)
		{
			MarkCapabilityFailure(1,
				TEXT("Shared pointer registration failed: ValueClass returned no type info; VM generic fallback unavailable."));
			MarkCapabilityFailure(2,
				TEXT("Weak pointer registration skipped because shared pointer registration failed."));
		}
		else
		{
		MarkCapabilityRegistered(1, true);
		Shared.Constructor("void f()", FUNC_NOJIT(FFoundationPointerBinds::ConstructShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.Constructor("void f(const TSharedPtr<T>& Other)", FUNC_NOJIT(FFoundationPointerBinds::CopyConstructShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.Destructor("void f()", FUNC_NOJIT(FFoundationPointerBinds::DestructShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.TemplateCallback("bool f(int&in Type, int&out ErrorMessage)",
			[](asITypeInfo* TemplateType, asCString* ErrorMessage) -> bool
			{
				return FFoundationPointerBinds::ValidateTemplate(TemplateType, ErrorMessage);
			});
		Shared.Method("TSharedPtr<T>& opAssign(const TSharedPtr<T>& Other)", FUNC_NOJIT(FFoundationPointerBinds::AssignShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.Method("bool IsValid() const no_discard", FUNC_NOJIT(FFoundationPointerBinds::IsValidShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.Method("void Reset()", FUNC_NOJIT(FFoundationPointerBinds::ResetShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.Method("bool opEquals(const TSharedPtr<T>& Other) const", FUNC_NOJIT(FFoundationPointerBinds::EqualsShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.Method("void Emplace()", FUNC_NOJIT(FFoundationPointerBinds::EmplaceShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.Method("void Emplace(const T&in Value)", FUNC_NOJIT(FFoundationPointerBinds::EmplaceSharedCopy));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.Method("T& Get() no_discard", FUNC_NOJIT(FFoundationPointerBinds::GetShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.Method("int32 GetRefCount() const no_discard", FUNC_NOJIT(FFoundationPointerBinds::GetSharedRefCount));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Shared.Method("bool opNotEquals(const TSharedPtr<T>& Other) const", FUNC_NOJIT(FFoundationPointerBinds::NotEqualsShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		}

		Flags.Alignment = alignof(FScriptWeakPointer);
		if (Shared.GetTypeInfo() == nullptr)
		{
			MarkCapabilityFailure(2,
				TEXT("Weak pointer registration skipped because shared pointer registration failed."));
		}
		else
		{
		auto Weak = FAngelscriptBinds::ValueClass(
			"TWeakPtr<class T>", sizeof(FScriptWeakPointer), Flags);
		if (Weak.GetTypeInfo() == nullptr)
		{
			MarkCapabilityFailure(2,
				TEXT("Weak pointer registration failed: ValueClass returned no type info; VM generic fallback unavailable."));
		}
		else
		{
		MarkCapabilityRegistered(2, true);
		Weak.Constructor("void f()", FUNC_NOJIT(FFoundationPointerBinds::ConstructWeak));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Weak.Constructor("void f(const TSharedPtr<T>& Other)", FUNC_NOJIT(FFoundationPointerBinds::ConstructWeakFromShared));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Weak.Constructor("void f(const TWeakPtr<T>& Other)", FUNC_NOJIT(FFoundationPointerBinds::CopyConstructWeak));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Weak.Destructor("void f()", FUNC_NOJIT(FFoundationPointerBinds::DestructWeak));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Weak.TemplateCallback("bool f(int&in Type, int&out ErrorMessage)",
			[](asITypeInfo* TemplateType, asCString* ErrorMessage) -> bool
			{
				return FFoundationPointerBinds::ValidateTemplate(TemplateType, ErrorMessage);
			});
		Weak.Method("TWeakPtr<T>& opAssign(const TWeakPtr<T>& Other)", FUNC_NOJIT(FFoundationPointerBinds::AssignWeak));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Weak.Method("bool IsValid() const no_discard", FUNC_NOJIT(FFoundationPointerBinds::IsValidWeak));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Weak.Method("bool IsExpired() const no_discard", FUNC_NOJIT(FFoundationPointerBinds::IsExpiredWeak));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Weak.Method("TSharedPtr<T> Pin() const no_discard", FUNC_NOJIT(FFoundationPointerBinds::PinWeak));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Weak.Method("void Reset()", FUNC_NOJIT(FFoundationPointerBinds::ResetWeak));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		}
		}

		FBindFlags UniqueFlags;
		UniqueFlags.bTemplate = true;
		UniqueFlags.TemplateType = "<T>";
		UniqueFlags.Alignment = alignof(FScriptUniquePointer);
		auto Unique = FAngelscriptBinds::ValueClass<FScriptUniquePointer>(
			"TUniquePtr<class T>", UniqueFlags);
		if (Unique.GetTypeInfo() == nullptr)
		{
			MarkCapabilityFailure(3,
				TEXT("Unique pointer registration failed: ValueClass returned no type info; VM generic fallback unavailable."));
		}
		else
		{
		MarkCapabilityRegistered(3, true);
		Unique.Constructor("void f()", FUNC_NOJIT(FFoundationPointerBinds::ConstructUnique));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Unique.Destructor("void f()", FUNC_NOJIT(FFoundationPointerBinds::DestructUnique));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Unique.TemplateCallback("bool f(int&in Type, int&out ErrorMessage)",
			[](asITypeInfo* TemplateType, asCString* ErrorMessage) -> bool
			{
				return FFoundationPointerBinds::ValidateTemplate(TemplateType, ErrorMessage);
			});
		Unique.Method("bool IsValid() const no_discard", FUNC_NOJIT(FFoundationPointerBinds::IsValidUnique));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Unique.Method("void Emplace()", FUNC_NOJIT(FFoundationPointerBinds::EmplaceUnique));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Unique.Method("void Emplace(const T&in Value)", FUNC_NOJIT(FFoundationPointerBinds::EmplaceUniqueCopy));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Unique.Method("void MoveAssignFrom(TUniquePtr<T>& Other)", FUNC_NOJIT(FFoundationPointerBinds::MoveAssignUnique));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Unique.Method("T& Get() no_discard", FUNC_NOJIT(FFoundationPointerBinds::GetUnique));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		Unique.Method("void Reset()", FUNC_NOJIT(FFoundationPointerBinds::ResetUnique));
		FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
		}

		AppendBindingCapabilities(RegisterNativeDelegateBindings());
		// Foundation registration is now driven by the removable Runtime
		// PreCompile callback, so the late static bind cannot be the only owner of
		// the Any family during a fresh compile.
		AppendBindingCapabilities(RegisterNativeAnyBindings());
		int32 RegisteredCount = 0;
		for (const FFoundationBindingCapability& Capability : GPendingCapabilities)
		{
			RegisteredCount += Capability.bRegistered ? 1 : 0;
		}
		if (RegisteredCount != GPendingCapabilities.Num())
		{
			ClearBindingPass();
			return false;
		}
		bPendingBindingPassValidated = HasExactExpectedBindingKeySet(GPendingBindingKeys)
			&& GPendingCapabilities.Num() == UE_ARRAY_COUNT(ExpectedBindingKeys);
		if (!bPendingBindingPassValidated)
		{
			GRegistrationState = ERegistrationState::Failed;
			ClearBindingPass();
		}
		return bPendingBindingPassValidated;
	}
}
