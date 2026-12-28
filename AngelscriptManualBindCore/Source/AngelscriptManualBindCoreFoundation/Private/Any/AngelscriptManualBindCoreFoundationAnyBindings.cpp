// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationAnyPrivate.h"
#include "AngelscriptManualBindCoreFoundationAnyObjectPrivate.h"
#include "AngelscriptManualBindCoreFoundationBindings.h"

#include "AngelscriptBinds.h"
#include "AngelscriptManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindFoundationAnyBindings, Log, All);

namespace AngelscriptAutoBind::Foundation
{
	FString BuildAnyCapabilityReason(
		bool bTypeRegistered,
		bool bMethodsRegistered,
		const TCHAR* FailureReason,
		const TCHAR* CollisionDecision)
	{
		if (!bTypeRegistered)
		{
			return FailureReason != nullptr
				? FString(FailureReason)
				: FString(TEXT("fany-value-class-registration-failed"));
		}
		if (!bMethodsRegistered)
		{
			return FString(TEXT("fany-method-registration-failed"));
		}
		if (CollisionDecision != nullptr
			&& FCString::Strcmp(CollisionDecision, TEXT("attach-existing-reflection-owner")) == 0)
		{
			return FString(TEXT("fany-reflection-fallback;fany-value-only;native-invoke-unavailable"));
		}
		if (CollisionDecision != nullptr
			&& FCString::Strcmp(CollisionDecision, TEXT("reuse-manual-foundation-owner")) == 0)
		{
			return FString(TEXT("fany-manual-owner-reuse;fany-value-only;native-invoke-unavailable"));
		}
		return FString(TEXT("fany-value-only;native-invoke-unavailable"));
	}

	namespace
	{
		enum class EAnyOwnerState : uint8
		{
			Absent,
			ReflectedFoundationOwner,
			ManualFoundationOwner,
			ExistingUnknownOwner,
		};

		static uint8 GAnyBufferFoundationOwnerMarker = 0;
		static uint8 GSharedPtrAnyFoundationOwnerMarker = 0;
		static uint8 GAnyFoundationOwnerMarker = 0;
		TMap<const asITypeInfo*, const void*> GManualAnyOwnerMarkers;

		EAnyOwnerState ClassifyAnyOwner(
			const char* Name,
			const UScriptStruct* ExpectedStruct,
			const void* FoundationMarker,
			SIZE_T ExpectedSize)
		{
			asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
			if (Engine == nullptr || Name == nullptr)
			{
				return EAnyOwnerState::ExistingUnknownOwner;
			}
			asITypeInfo* TypeInfo = Engine->GetTypeInfoByDecl(Name);
			if (TypeInfo == nullptr)
			{
				return EAnyOwnerState::Absent;
			}
			if (GManualAnyOwnerMarkers.FindRef(TypeInfo) == FoundationMarker)
			{
				return EAnyOwnerState::ManualFoundationOwner;
			}
			const asDWORD Flags = TypeInfo->GetFlags();
			if (TypeInfo->GetUserData() == ExpectedStruct
				&& (Flags & asOBJ_VALUE) != 0
				&& TypeInfo->GetSize() == ExpectedSize)
			{
				return EAnyOwnerState::ReflectedFoundationOwner;
			}
			return EAnyOwnerState::ExistingUnknownOwner;
		}
		FFoundationBindingCapability MakeAnyCapability(
			const TCHAR* Key,
			const TCHAR* Family,
			const TCHAR* ScriptName,
			const TCHAR* Signature,
			const TCHAR* QualifiedName,
			bool bTypeRegistered,
			bool bMethodsRegistered,
			const TCHAR* FailureReason = nullptr,
			const TCHAR* InCollisionDecision = nullptr)
		{
			FFoundationBindingCapability Capability;
			Capability.DependencyKey = Key;
			Capability.Family = Family;
			Capability.bRegistered = bTypeRegistered;
			Capability.bValueUsable = bTypeRegistered && bMethodsRegistered;
			Capability.bNativeInvokeUsable = false;
			Capability.bScriptUsable = Capability.bValueUsable;
			Capability.bScriptCallbackAvailable = false;
			Capability.ScriptName = ScriptName;
			Capability.CanonicalSignature = Signature;
			Capability.Fingerprint = FString::Printf(
				TEXT("origin=foundation;qualified=%s;owner=AngelscriptManualBindCoreFoundation;signature=%s;version=1"),
				QualifiedName, Signature);
			Capability.Origin = TEXT("foundation");
			Capability.OwnerModule = TEXT("AngelscriptManualBindCoreFoundation");
			Capability.RegisteredEpoch = bTypeRegistered ? GetRuntimeEpoch() : 0;
			Capability.CollisionDecision = bTypeRegistered
				? (InCollisionDecision != nullptr ? InCollisionDecision
					: TEXT("register-foundation-owner"))
				: (FailureReason != nullptr ? TEXT("reject-existing-owner-unknown")
					: TEXT("reject-registration-failure"));
			Capability.Reason = BuildAnyCapabilityReason(
				bTypeRegistered, bMethodsRegistered, FailureReason, InCollisionDecision);
			return Capability;
		}

		bool RegisterBufferMethods(FAngelscriptBinds& Binds, bool bIncludeLifecycle)
		{
			bool bSuccess = true;
			if (bIncludeLifecycle)
			{
				Binds.Constructor("void f()", FUNC_NOJIT(FFoundationAnyBinds::ConstructBuffer));
				Binds.Constructor("void f(const FAnyBuffer&in Other)", FUNC_NOJIT(FFoundationAnyBinds::CopyConstructBuffer));
				Binds.Destructor("void f()", FUNC_NOJIT(FFoundationAnyBinds::DestructBuffer));
				bSuccess &= Binds.Method(
					"FAnyBuffer& opAssign(const FAnyBuffer& Other)",
					FUNC_NOJIT(FFoundationAnyBinds::AssignBuffer)) >= 0;
			}
			bSuccess &= Binds.Method(
				"bool IsValid() const no_discard",
				FUNC_NOJIT(FFoundationAnyBinds::IsValidBuffer)) >= 0;
			bSuccess &= Binds.Method(
				"bool IsCurrent() const no_discard",
				FUNC_NOJIT(FFoundationAnyBinds::IsCurrentBuffer)) >= 0;
			bSuccess &= Binds.Method(
				"void Reset()",
				FUNC_NOJIT(FFoundationAnyBinds::ResetBuffer)) >= 0;
			bSuccess &= Binds.Method(
				"bool SetInt(int Value)",
				FUNC_NOJIT(FFoundationAnyBinds::SetBufferInt)) >= 0;
			bSuccess &= Binds.Method(
				"bool GetInt(int&out Value) const",
				FUNC_NOJIT(FFoundationAnyBinds::GetBufferInt)) >= 0;
			bSuccess &= Binds.Method(
				"bool SetValue(const ?&in Value)",
				FUNC_NOJIT(FFoundationAnyBinds::SetBufferValue)) >= 0;
			bSuccess &= Binds.Method(
				"bool GetValue(?&out Value) const",
				FUNC_NOJIT(FFoundationAnyBinds::GetBufferValue)) >= 0;
			bSuccess &= Binds.Method(
				"bool EqualsByValue(const FAnyBuffer&in Other) const",
				FUNC_NOJIT(FFoundationAnyBinds::EqualsBufferByValue)) >= 0;
			return bSuccess;
		}

		bool RegisterSharedMethods(FAngelscriptBinds& Binds, bool bIncludeLifecycle)
		{
			bool bSuccess = true;
			if (bIncludeLifecycle)
			{
				Binds.Constructor("void f()", FUNC_NOJIT(FFoundationAnyBinds::ConstructShared));
				Binds.Constructor("void f(const FSharedPtrAny&in Other)", FUNC_NOJIT(FFoundationAnyBinds::CopyConstructShared));
				Binds.Destructor("void f()", FUNC_NOJIT(FFoundationAnyBinds::DestructShared));
				bSuccess &= Binds.Method(
					"FSharedPtrAny& opAssign(const FSharedPtrAny& Other)",
					FUNC_NOJIT(FFoundationAnyBinds::AssignShared)) >= 0;
			}
			bSuccess &= Binds.Method(
				"bool IsValid() const no_discard",
				FUNC_NOJIT(FFoundationAnyBinds::IsValidShared)) >= 0;
			bSuccess &= Binds.Method(
				"bool IsCurrent() const no_discard",
				FUNC_NOJIT(FFoundationAnyBinds::IsCurrentShared)) >= 0;
			bSuccess &= Binds.Method(
				"void Reset()",
				FUNC_NOJIT(FFoundationAnyBinds::ResetShared)) >= 0;
			bSuccess &= Binds.Method(
				"int GetRefCount() const no_discard",
				FUNC_NOJIT(FFoundationAnyBinds::GetSharedRefCount)) >= 0;
			bSuccess &= Binds.Method(
				"bool SetInt(int Value)",
				FUNC_NOJIT(FFoundationAnyBinds::SetSharedInt)) >= 0;
			bSuccess &= Binds.Method(
				"bool GetInt(int&out Value) const",
				FUNC_NOJIT(FFoundationAnyBinds::GetSharedInt)) >= 0;
			bSuccess &= Binds.Method(
				"bool SetString(const FString&in Value)",
				FUNC_NOJIT(FFoundationAnyBinds::SetSharedString)) >= 0;
			bSuccess &= Binds.Method(
				"bool GetString(FString&out Value) const",
				FUNC_NOJIT(FFoundationAnyBinds::GetSharedString)) >= 0;
			bSuccess &= Binds.Method(
				"bool SetValue(const ?&in Value)",
				FUNC_NOJIT(FFoundationAnyBinds::SetSharedValue)) >= 0;
			bSuccess &= Binds.Method(
				"bool GetValue(?&out Value) const",
				FUNC_NOJIT(FFoundationAnyBinds::GetSharedValue)) >= 0;
			bSuccess &= Binds.Method(
				"bool EqualsByValue(const FSharedPtrAny&in Other) const",
				FUNC_NOJIT(FFoundationAnyBinds::EqualsSharedByValue)) >= 0;
			bSuccess &= Binds.Method(
				"bool EqualsByReference(const FSharedPtrAny&in Other) const",
				FUNC_NOJIT(FFoundationAnyBinds::EqualsSharedByReference)) >= 0;
			return bSuccess;
		}

		bool RegisterAnyMethods(FAngelscriptBinds& Binds, bool bIncludeLifecycle)
		{
			bool bSuccess = true;
			if (bIncludeLifecycle)
			{
				Binds.Constructor("void f()", FUNC_NOJIT(FFoundationAnyBinds::ConstructAny));
				Binds.Constructor("void f(const FAny&in Other)", FUNC_NOJIT(FFoundationAnyBinds::CopyConstructAny));
				Binds.Destructor("void f()", FUNC_NOJIT(FFoundationAnyBinds::DestructAny));
				bSuccess &= Binds.Method(
					"FAny& opAssign(const FAny& Other)",
					FUNC_NOJIT(FFoundationAnyBinds::AssignAny)) >= 0;
			}
			bSuccess &= Binds.Method("int GetMode() const no_discard", FUNC_NOJIT(FFoundationAnyBinds::GetAnyMode)) >= 0;
			bSuccess &= Binds.Method("bool IsValid() const no_discard", FUNC_NOJIT(FFoundationAnyBinds::IsValidAny)) >= 0;
			bSuccess &= Binds.Method("bool IsCurrent() const no_discard", FUNC_NOJIT(FFoundationAnyBinds::IsCurrentAny)) >= 0;
			bSuccess &= Binds.Method("bool IsTypedNull() const no_discard", FUNC_NOJIT(FFoundationAnyBinds::IsTypedNullAny)) >= 0;
			bSuccess &= Binds.Method("void Reset()", FUNC_NOJIT(FFoundationAnyBinds::ResetAny)) >= 0;
			bSuccess &= Binds.Method("bool SetInt(int Value)", FUNC_NOJIT(FFoundationAnyBinds::SetAnyInt)) >= 0;
			bSuccess &= Binds.Method("bool GetInt(int&out Value) const", FUNC_NOJIT(FFoundationAnyBinds::GetAnyInt)) >= 0;
			bSuccess &= Binds.Method("bool SetString(const FString&in Value)", FUNC_NOJIT(FFoundationAnyBinds::SetAnyString)) >= 0;
			bSuccess &= Binds.Method("bool GetString(FString&out Value) const", FUNC_NOJIT(FFoundationAnyBinds::GetAnyString)) >= 0;
			bSuccess &= Binds.Method("bool SetValue(const ?&in Value)", FUNC_NOJIT(FFoundationAnyBinds::SetAnyValue)) >= 0;
			bSuccess &= Binds.Method("bool GetValue(?&out Value) const", FUNC_NOJIT(FFoundationAnyBinds::GetAnyValue)) >= 0;
			bSuccess &= Binds.Method("bool SetWeakObject(const ?&in Value)", FUNC_NOJIT(FFoundationAnyBinds::SetAnyWeakObjectValue)) >= 0;
			bSuccess &= Binds.Method("bool SetStrongObject(const ?&in Value)", FUNC_NOJIT(FFoundationAnyBinds::SetAnyStrongObjectValue)) >= 0;
			bSuccess &= Binds.Method("bool GetObject(?&out Value) const", FUNC_NOJIT(FFoundationAnyBinds::GetAnyObjectValue)) >= 0;
			return bSuccess;
		}

		struct FAnyMethodParameterExpectation
		{
			const char* TypeDeclaration = nullptr;
			asDWORD Flags = 0;
			bool bWildcard = false;
		};

		struct FAnyMethodExpectation
		{
			const char* Name = nullptr;
			const char* ReturnType = nullptr;
			int32 ParameterCount = 0;
			bool bReadOnly = false;
			const FAnyMethodParameterExpectation* Parameters = nullptr;
			asDWORD ReturnFlags = asTM_NONE;
		};

		bool IsAnyPrimitiveTypeId(int TypeId)
		{
			return TypeId >= asTYPEID_BOOL && TypeId <= asTYPEID_FLOAT64;
		}

		bool AreAnyTypeAndFlagsEquivalent(
			int ExpectedTypeId,
			asDWORD ExpectedFlags,
			int ActualTypeId,
			asDWORD ActualFlags)
		{
			if (ExpectedTypeId != ActualTypeId)
			{
				return false;
			}
			const asDWORD ReferenceMask = asTM_INREF | asTM_OUTREF | asTM_INOUTREF;
			if ((ExpectedFlags & ReferenceMask) != (ActualFlags & ReferenceMask))
			{
				return false;
			}
			if ((ExpectedFlags & ReferenceMask) != 0)
			{
				return ExpectedFlags == ActualFlags;
			}
			if (IsAnyPrimitiveTypeId(ExpectedTypeId))
			{
				return (ExpectedFlags & ~asTM_CONST) == (ActualFlags & ~asTM_CONST);
			}
			return ExpectedFlags == ActualFlags;
		}

		bool HasUniqueAnyMethod(
			asITypeInfo* TypeInfo,
			asIScriptEngine* Engine,
			const FAnyMethodExpectation& Expected)
		{
			if (TypeInfo == nullptr || Engine == nullptr || Expected.Name == nullptr
				|| Expected.ReturnType == nullptr)
			{
				return false;
			}
			const int ExpectedReturnTypeId = Engine->GetTypeIdByDecl(Expected.ReturnType);
			if (ExpectedReturnTypeId < 0)
			{
				return false;
			}
			int32 MatchCount = 0;
			for (asUINT Index = 0; Index < TypeInfo->GetMethodCount(); ++Index)
			{
				asIScriptFunction* Candidate = TypeInfo->GetMethodByIndex(Index);
				if (Candidate == nullptr
					|| Candidate->GetFuncType() != asFUNC_SYSTEM
					|| Candidate->GetObjectType() != TypeInfo
					|| FCStringAnsi::Strcmp(Candidate->GetName(), Expected.Name) != 0
					|| Candidate->IsReadOnly() != Expected.bReadOnly
					|| Candidate->GetParamCount() != static_cast<asUINT>(Expected.ParameterCount))
				{
					continue;
				}
				asDWORD ReturnFlags = 0;
				if (Candidate->GetReturnTypeId(&ReturnFlags) != ExpectedReturnTypeId
					|| ReturnFlags != Expected.ReturnFlags)
				{
					continue;
				}
				bool bParametersMatch = Expected.Parameters == nullptr;
				if (Expected.Parameters != nullptr)
				{
					bParametersMatch = true;
					for (int32 ParameterIndex = 0; ParameterIndex < Expected.ParameterCount; ++ParameterIndex)
					{
						const FAnyMethodParameterExpectation& ExpectedParameter =
							Expected.Parameters[ParameterIndex];
						int ActualTypeId = -1;
						asDWORD ActualFlags = 0;
						if (Candidate->GetParam(ParameterIndex, &ActualTypeId, &ActualFlags) < 0
							|| (ExpectedParameter.bWildcard
								? ((ActualFlags & (asTM_INREF | asTM_OUTREF | asTM_INOUTREF | asTM_CONST))
									!= ExpectedParameter.Flags)
								: !AreAnyTypeAndFlagsEquivalent(
									Engine->GetTypeIdByDecl(ExpectedParameter.TypeDeclaration),
									ExpectedParameter.Flags, ActualTypeId, ActualFlags)))
						{
							bParametersMatch = false;
							break;
						}
					}
				}
				if (!bParametersMatch)
				{
					continue;
				}
				++MatchCount;
			}
			if (MatchCount != 1)
			{
				UE_LOG(LogAngelscriptAutoBindFoundationAnyBindings, Error,
					TEXT("Foundation Any method matcher expected %hs return=%d readonly=%s params=%d but found %d exact matches"),
					Expected.Name, ExpectedReturnTypeId,
					Expected.bReadOnly ? TEXT("true") : TEXT("false"),
					Expected.ParameterCount, MatchCount);
				for (asUINT Index = 0; Index < TypeInfo->GetMethodCount(); ++Index)
				{
					asIScriptFunction* Candidate = TypeInfo->GetMethodByIndex(Index);
					if (Candidate == nullptr
						|| FCStringAnsi::Strcmp(Candidate->GetName(), Expected.Name) != 0)
					{
						continue;
					}
					asDWORD ReturnFlags = 0;
					const int ActualReturnTypeId = Candidate->GetReturnTypeId(&ReturnFlags);
					UE_LOG(LogAngelscriptAutoBindFoundationAnyBindings, Error,
						TEXT("Foundation Any method candidate func=%d object-match=%s return=%d return-flags=%u readonly=%s params=%u"),
						static_cast<int32>(Candidate->GetFuncType()),
						Candidate->GetObjectType() == TypeInfo ? TEXT("true") : TEXT("false"),
						ActualReturnTypeId, static_cast<uint32>(ReturnFlags),
						Candidate->IsReadOnly() ? TEXT("true") : TEXT("false"),
						Candidate->GetParamCount());
					for (asUINT ParameterIndex = 0; ParameterIndex < Candidate->GetParamCount(); ++ParameterIndex)
					{
						int ActualTypeId = -1;
						asDWORD ActualFlags = 0;
						Candidate->GetParam(ParameterIndex, &ActualTypeId, &ActualFlags);
						const FAnyMethodParameterExpectation* ExpectedParameter =
							Expected.Parameters != nullptr
							&& ParameterIndex < static_cast<asUINT>(Expected.ParameterCount)
							? &Expected.Parameters[ParameterIndex] : nullptr;
						const int ExpectedTypeId = ExpectedParameter != nullptr
							&& !ExpectedParameter->bWildcard
							? Engine->GetTypeIdByDecl(ExpectedParameter->TypeDeclaration) : -1;
						UE_LOG(LogAngelscriptAutoBindFoundationAnyBindings, Error,
							TEXT("Foundation Any method parameter %u actual-type=%d actual-flags=%u expected-type=%d expected-flags=%u wildcard=%s"),
							ParameterIndex, ActualTypeId, static_cast<uint32>(ActualFlags),
							ExpectedTypeId,
							ExpectedParameter != nullptr ? static_cast<uint32>(ExpectedParameter->Flags) : 0u,
							ExpectedParameter != nullptr && ExpectedParameter->bWildcard
								? TEXT("true") : TEXT("false"));
					}
				}
			}
			return MatchCount == 1;
		}

		bool ValidateAnyTypeSurface(
			FAngelscriptBinds& Binds,
			const FAnyMethodExpectation* RequiredMethods,
			int32 RequiredMethodCount)
		{
			asITypeInfo* TypeInfo = Binds.GetTypeInfo();
			asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
			if (TypeInfo == nullptr || Engine == nullptr)
			{
				UE_LOG(LogAngelscriptAutoBindFoundationAnyBindings, Error,
					TEXT("Foundation Any surface validation has no type or script engine"));
				return false;
			}
			int32 DefaultConstructorCount = 0;
			int32 CopyConstructorCount = 0;
			int32 DestructorCount = 0;
			const int VoidTypeId = Engine->GetTypeIdByDecl("void");
			for (asUINT Index = 0; Index < TypeInfo->GetBehaviourCount(); ++Index)
			{
				asEBehaviours Behaviour = asBEHAVE_CONSTRUCT;
				asIScriptFunction* Function = TypeInfo->GetBehaviourByIndex(Index, &Behaviour);
				if (Function == nullptr)
				{
					continue;
				}
				if (Function->GetFuncType() != asFUNC_SYSTEM
					|| Function->GetObjectType() != TypeInfo)
				{
					continue;
				}
				asDWORD ReturnFlags = 0;
				const bool bVoidReturn = Function->GetReturnTypeId(&ReturnFlags) == VoidTypeId
					&& ReturnFlags == asTM_NONE;
				if (Behaviour == asBEHAVE_CONSTRUCT && bVoidReturn)
				{
					if (Function->GetParamCount() == 0)
					{
						++DefaultConstructorCount;
					}
					else if (Function->GetParamCount() == 1)
					{
						int ActualTypeId = -1;
						asDWORD ActualFlags = 0;
						if (Function->GetParam(0, &ActualTypeId, &ActualFlags) >= 0
							&& ActualTypeId == TypeInfo->GetTypeId()
					// AngelScript normalizes registered copy-constructor metadata to
					// const inout-ref even when the declaration is explicitly const T&in.
					&& ActualFlags == (asTM_INOUTREF | asTM_CONST))
						{
							++CopyConstructorCount;
						}
					}
				}
				else if (Behaviour == asBEHAVE_DESTRUCT && Function->GetParamCount() == 0
					&& bVoidReturn)
				{
					++DestructorCount;
				}
			}
			if (DefaultConstructorCount != 1 || CopyConstructorCount != 1 || DestructorCount != 1)
			{
				UE_LOG(LogAngelscriptAutoBindFoundationAnyBindings, Error,
					TEXT("Foundation Any surface validation rejected lifecycle: default=%d copy=%d destructor=%d"),
					DefaultConstructorCount, CopyConstructorCount, DestructorCount);
				for (asUINT Index = 0; Index < TypeInfo->GetBehaviourCount(); ++Index)
				{
					asEBehaviours Behaviour = asBEHAVE_CONSTRUCT;
					asIScriptFunction* Function = TypeInfo->GetBehaviourByIndex(Index, &Behaviour);
					if (Function == nullptr
						|| (Behaviour != asBEHAVE_CONSTRUCT && Behaviour != asBEHAVE_DESTRUCT))
					{
						continue;
					}
					asDWORD ActualReturnFlags = 0;
					const int ActualReturnTypeId = Function->GetReturnTypeId(&ActualReturnFlags);
					int ActualParameterTypeId = -1;
					asDWORD ActualParameterFlags = 0;
					if (Function->GetParamCount() > 0)
					{
						Function->GetParam(0, &ActualParameterTypeId, &ActualParameterFlags);
					}
					UE_LOG(LogAngelscriptAutoBindFoundationAnyBindings, Error,
						TEXT("Foundation Any lifecycle candidate behaviour=%d func=%d object-match=%s return=%d return-flags=%u params=%u param0-type=%d param0-flags=%u expected-self=%d"),
						static_cast<int32>(Behaviour), static_cast<int32>(Function->GetFuncType()),
						Function->GetObjectType() == TypeInfo ? TEXT("true") : TEXT("false"),
						ActualReturnTypeId, static_cast<uint32>(ActualReturnFlags),
						Function->GetParamCount(), ActualParameterTypeId,
						static_cast<uint32>(ActualParameterFlags), TypeInfo->GetTypeId());
				}
				return false;
			}
			for (int32 Index = 0; Index < RequiredMethodCount; ++Index)
			{
				if (!HasUniqueAnyMethod(TypeInfo, Engine, RequiredMethods[Index]))
				{
					UE_LOG(LogAngelscriptAutoBindFoundationAnyBindings, Error,
						TEXT("Foundation Any surface validation rejected method %hs"),
						RequiredMethods[Index].Name);
					return false;
				}
			}
			return true;
		}
	}

	void FFoundationAnyBinds::ConstructBuffer(FAnyBuffer* Address)
	{
		new (Address) FAnyBuffer();
	}

	void FFoundationAnyBinds::CopyConstructBuffer(FAnyBuffer* Address, const FAnyBuffer& Other)
	{
		new (Address) FAnyBuffer(Other);
	}

	void FFoundationAnyBinds::DestructBuffer(FAnyBuffer* Address)
	{
		Address->~FAnyBuffer();
	}

	FAnyBuffer& FFoundationAnyBinds::AssignBuffer(FAnyBuffer& Value, const FAnyBuffer& Other)
	{
		Value.Assign(Other);
		return Value;
	}

	bool FFoundationAnyBinds::IsValidBuffer(const FAnyBuffer& Value)
	{
		return Value.IsValid();
	}

	bool FFoundationAnyBinds::IsCurrentBuffer(const FAnyBuffer& Value)
	{
		return Value.IsCurrent();
	}

	void FFoundationAnyBinds::ResetBuffer(FAnyBuffer& Value)
	{
		Value.Reset();
	}

	bool FFoundationAnyBinds::SetBufferInt(FAnyBuffer& Value, int32 Input)
	{
		return Value.SetInt(Input);
	}

	bool FFoundationAnyBinds::GetBufferInt(const FAnyBuffer& Value, int32& Output)
	{
		return Value.GetInt(Output);
	}

	bool FFoundationAnyBinds::SetBufferValue(FAnyBuffer& Value, void* Input, int32 TypeId)
	{
		FTypeSnapshot Snapshot;
		return Input != nullptr && ResolveTypeById(TypeId, Snapshot)
			&& Value.SetValue(Snapshot.Token, Input);
	}

	bool FFoundationAnyBinds::GetBufferValue(
		const FAnyBuffer& Value, void* Output, int32 TypeId)
	{
		FTypeSnapshot Snapshot;
		return Output != nullptr && ResolveTypeById(TypeId, Snapshot)
			&& Value.GetValue(Snapshot.Token, Output);
	}

	bool FFoundationAnyBinds::EqualsBufferByValue(
		const FAnyBuffer& Value, const FAnyBuffer& Other)
	{
		return Value.EqualsByValue(Other);
	}

	void FFoundationAnyBinds::ConstructShared(FSharedPtrAny* Address)
	{
		new (Address) FSharedPtrAny();
	}

	void FFoundationAnyBinds::CopyConstructShared(FSharedPtrAny* Address, const FSharedPtrAny& Other)
	{
		new (Address) FSharedPtrAny(Other);
	}

	void FFoundationAnyBinds::DestructShared(FSharedPtrAny* Address)
	{
		Address->~FSharedPtrAny();
	}

	FSharedPtrAny& FFoundationAnyBinds::AssignShared(
		FSharedPtrAny& Value, const FSharedPtrAny& Other)
	{
		Value.Assign(Other);
		return Value;
	}

	bool FFoundationAnyBinds::IsValidShared(const FSharedPtrAny& Value)
	{
		return Value.IsValid();
	}

	bool FFoundationAnyBinds::IsCurrentShared(const FSharedPtrAny& Value)
	{
		return Value.IsCurrent();
	}

	void FFoundationAnyBinds::ResetShared(FSharedPtrAny& Value)
	{
		Value.Reset();
	}

	int32 FFoundationAnyBinds::GetSharedRefCount(const FSharedPtrAny& Value)
	{
		return Value.GetRefCount();
	}

	bool FFoundationAnyBinds::SetSharedInt(FSharedPtrAny& Value, int32 Input)
	{
		return Value.SetInt(Input);
	}

	bool FFoundationAnyBinds::GetSharedInt(const FSharedPtrAny& Value, int32& Output)
	{
		return Value.GetInt(Output);
	}

	bool FFoundationAnyBinds::SetSharedString(FSharedPtrAny& Value, const FString& Input)
	{
		return Value.SetString(Input);
	}

	bool FFoundationAnyBinds::GetSharedString(const FSharedPtrAny& Value, FString& Output)
	{
		return Value.GetString(Output);
	}

	bool FFoundationAnyBinds::SetSharedValue(FSharedPtrAny& Value, void* Input, int32 TypeId)
	{
		FTypeSnapshot Snapshot;
		return Input != nullptr && ResolveTypeById(TypeId, Snapshot)
			&& Value.SetValue(Snapshot.Token, Input);
	}

	bool FFoundationAnyBinds::GetSharedValue(
		const FSharedPtrAny& Value, void* Output, int32 TypeId)
	{
		FTypeSnapshot Snapshot;
		return Output != nullptr && ResolveTypeById(TypeId, Snapshot)
			&& Value.GetValue(Snapshot.Token, Output);
	}

	bool FFoundationAnyBinds::EqualsSharedByValue(
		const FSharedPtrAny& Value, const FSharedPtrAny& Other)
	{
		return Value.EqualsByValue(Other);
	}

	bool FFoundationAnyBinds::EqualsSharedByReference(
		const FSharedPtrAny& Value, const FSharedPtrAny& Other)
	{
		return Value.EqualsByReference(Other);
	}

	void FFoundationAnyBinds::ConstructAny(FAny* Address)
	{
		new (Address) FAny();
	}

	void FFoundationAnyBinds::CopyConstructAny(FAny* Address, const FAny& Other)
	{
		new (Address) FAny(Other);
	}

	void FFoundationAnyBinds::DestructAny(FAny* Address)
	{
		Address->~FAny();
	}

	FAny& FFoundationAnyBinds::AssignAny(FAny& Value, const FAny& Other)
	{
		Value.Assign(Other);
		return Value;
	}

	int32 FFoundationAnyBinds::GetAnyMode(const FAny& Value)
	{
		return static_cast<int32>(Value.GetMode());
	}

	bool FFoundationAnyBinds::IsValidAny(const FAny& Value)
	{
		return Value.IsValid();
	}

	bool FFoundationAnyBinds::IsCurrentAny(const FAny& Value)
	{
		return Value.IsCurrent();
	}

	bool FFoundationAnyBinds::IsTypedNullAny(const FAny& Value)
	{
		return Value.IsTypedNull();
	}

	void FFoundationAnyBinds::ResetAny(FAny& Value)
	{
		Value.Reset();
	}

	bool FFoundationAnyBinds::SetAnyInt(FAny& Value, int32 Input)
	{
		return Value.SetInt(Input);
	}

	bool FFoundationAnyBinds::GetAnyInt(const FAny& Value, int32& Output)
	{
		return Value.GetInt(Output);
	}

	bool FFoundationAnyBinds::SetAnyString(FAny& Value, const FString& Input)
	{
		return Value.SetString(Input);
	}

	bool FFoundationAnyBinds::GetAnyString(const FAny& Value, FString& Output)
	{
		return Value.GetString(Output);
	}

	bool FFoundationAnyBinds::SetAnyValue(FAny& Value, void* Input, int32 TypeId)
	{
		if (Input == nullptr || !IsInGameThread())
		{
			return false;
		}
		if ((TypeId & asTYPEID_OBJHANDLE) != 0)
		{
			FTypeToken Token;
			UClass* DeclaredClass = nullptr;
			UObject* Object = nullptr;
			FString Reason;
			return ResolveAnyUObjectArgument(
				Input, TypeId, Token, DeclaredClass, Object, Reason)
				&& Value.SetWeakObject(Token, DeclaredClass, Object);
		}
		FTypeToken Token;
		return ResolveAnyTypeToken(TypeId, Token) && Value.SetValue(Token, Input);
	}

	bool FFoundationAnyBinds::GetAnyValue(
		const FAny& Value, void* Output, int32 TypeId)
	{
		if (Output == nullptr || !IsInGameThread())
		{
			return false;
		}
		if ((TypeId & asTYPEID_OBJHANDLE) != 0)
		{
			return GetAnyObjectValue(Value, Output, TypeId);
		}
		FTypeToken Token;
		return ResolveAnyTypeToken(TypeId, Token)
			&& Value.GetValue(Token, Output);
	}

	bool FFoundationAnyBinds::SetAnyWeakObjectValue(
		FAny& Value, void* Input, int32 TypeId)
	{
		FTypeToken Token;
		UClass* DeclaredClass = nullptr;
		UObject* Object = nullptr;
		FString Reason;
		return ResolveAnyUObjectArgument(
			Input, TypeId, Token, DeclaredClass, Object, Reason)
			&& Value.SetWeakObject(Token, DeclaredClass, Object);
	}

	bool FFoundationAnyBinds::SetAnyStrongObjectValue(
		FAny& Value, void* Input, int32 TypeId)
	{
		FTypeToken Token;
		UClass* DeclaredClass = nullptr;
		UObject* Object = nullptr;
		FString Reason;
		return ResolveAnyUObjectArgument(
			Input, TypeId, Token, DeclaredClass, Object, Reason)
			&& Value.SetStrongObject(Token, DeclaredClass, Object);
	}

	bool FFoundationAnyBinds::GetAnyObjectValue(
		const FAny& Value, void* Output, int32 TypeId)
	{
		FTypeToken Token;
		UClass* DeclaredClass = nullptr;
		UObject** Address = nullptr;
		FString Reason;
		if (!ResolveAnyUObjectOutput(Output, TypeId, Token, DeclaredClass, Address, Reason)
			|| Address == nullptr)
		{
			return false;
		}
		UObject* Object = nullptr;
		if (!Value.GetObject(Token, Object))
		{
			return false;
		}
		*Address = Object;
		return true;
	}

	TArray<FFoundationBindingCapability> RegisterNativeAnyBindingsInternal(
		bool bVerifyExistingEngineOnly)
	{
		TArray<FFoundationBindingCapability> Capabilities;
		if (!IsInGameThread())
		{
			return Capabilities;
		}
		FBindFlags Flags;
		Flags.ExtraFlags |= asOBJ_APP_CLASS_CDAK;
		bool bBufferTypeRegistered = false;
		bool bBufferMethodsRegistered = false;
		FString BufferFailureReason;
		const TCHAR* BufferCollisionDecision = nullptr;
		static const FAnyMethodParameterExpectation BufferAssignParameters[] = {
			{"FAnyBuffer", asTM_INOUTREF | asTM_CONST, false}};
		static const FAnyMethodParameterExpectation BufferSetIntParameters[] = {
			{"int", asTM_NONE, false}};
		static const FAnyMethodParameterExpectation BufferGetIntParameters[] = {
			{"int", asTM_OUTREF, false}};
		static const FAnyMethodParameterExpectation BufferSetValueParameters[] = {
			{nullptr, asTM_INREF | asTM_CONST, true}};
		static const FAnyMethodParameterExpectation BufferGetValueParameters[] = {
			{nullptr, asTM_OUTREF, true}};
		static const FAnyMethodParameterExpectation BufferEqualsParameters[] = {
			{"FAnyBuffer", asTM_INREF | asTM_CONST, false}};
		static const FAnyMethodExpectation BufferMethods[] = {
			{"opAssign", "FAnyBuffer", 1, false, BufferAssignParameters, asTM_INOUTREF},
			{"IsValid", "bool", 0, true},
			{"IsCurrent", "bool", 0, true},
			{"Reset", "void", 0, false},
			{"SetInt", "bool", 1, false, BufferSetIntParameters},
			{"GetInt", "bool", 1, true, BufferGetIntParameters},
			{"SetValue", "bool", 1, false, BufferSetValueParameters},
			{"GetValue", "bool", 1, true, BufferGetValueParameters},
			{"EqualsByValue", "bool", 1, true, BufferEqualsParameters}};
		const EAnyOwnerState BufferOwner = ClassifyAnyOwner(
			"FAnyBuffer", FAnyBuffer::StaticStruct(), &GAnyBufferFoundationOwnerMarker,
			sizeof(FAnyBuffer));
		if (BufferOwner == EAnyOwnerState::Absent)
		{
			if (bVerifyExistingEngineOnly)
			{
				BufferFailureReason = TEXT("fany-existing-surface-missing");
			}
			else
			{
				FAngelscriptBinds Buffer = FAngelscriptBinds::ValueClass<FAnyBuffer>("FAnyBuffer", Flags);
				bBufferTypeRegistered = Buffer.GetTypeInfo() != nullptr;
				bBufferMethodsRegistered = bBufferTypeRegistered
					&& RegisterBufferMethods(Buffer, true)
					&& ValidateAnyTypeSurface(Buffer, BufferMethods, UE_ARRAY_COUNT(BufferMethods));
				if (bBufferTypeRegistered)
				{
					GManualAnyOwnerMarkers.Add(Buffer.GetTypeInfo(), &GAnyBufferFoundationOwnerMarker);
				}
				BufferCollisionDecision = TEXT("register-fallback-owner");
			}
		}
		else if (BufferOwner == EAnyOwnerState::ReflectedFoundationOwner)
		{
			FAngelscriptBinds Buffer = FAngelscriptBinds::ExistingClass("FAnyBuffer");
			bBufferTypeRegistered = Buffer.GetTypeInfo() != nullptr;
			bBufferMethodsRegistered = bBufferTypeRegistered
				&& (bVerifyExistingEngineOnly
					? true
					: RegisterBufferMethods(Buffer, false))
				&& ValidateAnyTypeSurface(Buffer, BufferMethods, UE_ARRAY_COUNT(BufferMethods));
			BufferCollisionDecision = TEXT("attach-existing-reflection-owner");
		}
		else if (BufferOwner == EAnyOwnerState::ManualFoundationOwner)
		{
			FAngelscriptBinds Buffer = FAngelscriptBinds::ExistingClass("FAnyBuffer");
			bBufferTypeRegistered = Buffer.GetTypeInfo() != nullptr;
			bBufferMethodsRegistered = bBufferTypeRegistered
				&& ValidateAnyTypeSurface(Buffer, BufferMethods, UE_ARRAY_COUNT(BufferMethods));
			BufferCollisionDecision = TEXT("reuse-manual-foundation-owner");
		}
		else
		{
			BufferFailureReason = TEXT("fany-type-name-collision-existing-owner");
		}
		Capabilities.Add(MakeAnyCapability(
			TEXT("Foundation.FAnyBuffer.v1"), TEXT("FAnyBuffer"), TEXT("FAnyBuffer"),
			TEXT("value-first;inline-generic;primitive-or-POD-safe"), TEXT("FAnyBuffer"),
			bBufferTypeRegistered, bBufferMethodsRegistered,
			BufferFailureReason.IsEmpty() ? nullptr : *BufferFailureReason, BufferCollisionDecision));

		bool bSharedTypeRegistered = false;
		bool bSharedMethodsRegistered = false;
		FString SharedFailureReason;
		const TCHAR* SharedCollisionDecision = nullptr;
		static const FAnyMethodParameterExpectation SharedAssignParameters[] = {
			{"FSharedPtrAny", asTM_INOUTREF | asTM_CONST, false}};
		static const FAnyMethodParameterExpectation SharedSetIntParameters[] = {
			{"int", asTM_NONE, false}};
		static const FAnyMethodParameterExpectation SharedGetIntParameters[] = {
			{"int", asTM_OUTREF, false}};
		static const FAnyMethodParameterExpectation SharedSetStringParameters[] = {
			{"FString", asTM_INREF | asTM_CONST, false}};
		static const FAnyMethodParameterExpectation SharedGetStringParameters[] = {
			{"FString", asTM_OUTREF, false}};
		static const FAnyMethodParameterExpectation SharedSetValueParameters[] = {
			{nullptr, asTM_INREF | asTM_CONST, true}};
		static const FAnyMethodParameterExpectation SharedGetValueParameters[] = {
			{nullptr, asTM_OUTREF, true}};
		static const FAnyMethodParameterExpectation SharedEqualsParameters[] = {
			{"FSharedPtrAny", asTM_INREF | asTM_CONST, false}};
		static const FAnyMethodExpectation SharedMethods[] = {
			{"opAssign", "FSharedPtrAny", 1, false, SharedAssignParameters, asTM_INOUTREF},
			{"IsValid", "bool", 0, true},
			{"IsCurrent", "bool", 0, true},
			{"Reset", "void", 0, false},
			{"GetRefCount", "int", 0, true},
			{"SetInt", "bool", 1, false, SharedSetIntParameters},
			{"GetInt", "bool", 1, true, SharedGetIntParameters},
			{"SetString", "bool", 1, false, SharedSetStringParameters},
			{"GetString", "bool", 1, true, SharedGetStringParameters},
			{"SetValue", "bool", 1, false, SharedSetValueParameters},
			{"GetValue", "bool", 1, true, SharedGetValueParameters},
			{"EqualsByValue", "bool", 1, true, SharedEqualsParameters},
			{"EqualsByReference", "bool", 1, true, SharedEqualsParameters}};
		const EAnyOwnerState SharedOwner = ClassifyAnyOwner(
			"FSharedPtrAny", FSharedPtrAny::StaticStruct(), &GSharedPtrAnyFoundationOwnerMarker,
			sizeof(FSharedPtrAny));
		if (SharedOwner == EAnyOwnerState::Absent)
		{
			if (bVerifyExistingEngineOnly)
			{
				SharedFailureReason = TEXT("fany-existing-surface-missing");
			}
			else
			{
				FAngelscriptBinds Shared = FAngelscriptBinds::ValueClass<FSharedPtrAny>("FSharedPtrAny", Flags);
				bSharedTypeRegistered = Shared.GetTypeInfo() != nullptr;
				bSharedMethodsRegistered = bSharedTypeRegistered
					&& RegisterSharedMethods(Shared, true)
					&& ValidateAnyTypeSurface(Shared, SharedMethods, UE_ARRAY_COUNT(SharedMethods));
				if (bSharedTypeRegistered)
				{
					GManualAnyOwnerMarkers.Add(Shared.GetTypeInfo(), &GSharedPtrAnyFoundationOwnerMarker);
				}
				SharedCollisionDecision = TEXT("register-fallback-owner");
			}
		}
		else if (SharedOwner == EAnyOwnerState::ReflectedFoundationOwner)
		{
			FAngelscriptBinds Shared = FAngelscriptBinds::ExistingClass("FSharedPtrAny");
			bSharedTypeRegistered = Shared.GetTypeInfo() != nullptr;
			bSharedMethodsRegistered = bSharedTypeRegistered
				&& (bVerifyExistingEngineOnly
					? true
					: RegisterSharedMethods(Shared, false))
				&& ValidateAnyTypeSurface(Shared, SharedMethods, UE_ARRAY_COUNT(SharedMethods));
			SharedCollisionDecision = TEXT("attach-existing-reflection-owner");
		}
		else if (SharedOwner == EAnyOwnerState::ManualFoundationOwner)
		{
			FAngelscriptBinds Shared = FAngelscriptBinds::ExistingClass("FSharedPtrAny");
			bSharedTypeRegistered = Shared.GetTypeInfo() != nullptr;
			bSharedMethodsRegistered = bSharedTypeRegistered
				&& ValidateAnyTypeSurface(Shared, SharedMethods, UE_ARRAY_COUNT(SharedMethods));
			SharedCollisionDecision = TEXT("reuse-manual-foundation-owner");
		}
		else
		{
			SharedFailureReason = TEXT("fany-type-name-collision-existing-owner");
		}
		Capabilities.Add(MakeAnyCapability(
			TEXT("Foundation.FSharedPtrAny.v1"), TEXT("FSharedPtrAny"), TEXT("FSharedPtrAny"),
			TEXT("value-first;generic;primitive-or-curated-FString;non-UObject;captured-owner"), TEXT("FSharedPtrAny"),
			bSharedTypeRegistered, bSharedMethodsRegistered,
			SharedFailureReason.IsEmpty() ? nullptr : *SharedFailureReason, SharedCollisionDecision));

		bool bAnyTypeRegistered = false;
		bool bAnyMethodsRegistered = false;
		FString AnyFailureReason;
		const TCHAR* AnyCollisionDecision = nullptr;
		static const FAnyMethodParameterExpectation AnyAssignParameters[] = {
			{"FAny", asTM_INOUTREF | asTM_CONST, false}};
		static const FAnyMethodParameterExpectation AnySetIntParameters[] = {
			{"int", asTM_NONE, false}};
		static const FAnyMethodParameterExpectation AnyGetIntParameters[] = {
			{"int", asTM_OUTREF, false}};
		static const FAnyMethodParameterExpectation AnySetStringParameters[] = {
			{"FString", asTM_INREF | asTM_CONST, false}};
		static const FAnyMethodParameterExpectation AnyGetStringParameters[] = {
			{"FString", asTM_OUTREF, false}};
		static const FAnyMethodParameterExpectation AnySetObjectParameters[] = {
			{nullptr, asTM_INREF | asTM_CONST, true}};
		static const FAnyMethodParameterExpectation AnyGetObjectParameters[] = {
			{nullptr, asTM_OUTREF, true}};
		static const FAnyMethodExpectation AnyMethods[] = {
			{"opAssign", "FAny", 1, false, AnyAssignParameters, asTM_INOUTREF},
			{"GetMode", "int", 0, true},
			{"IsValid", "bool", 0, true},
			{"IsCurrent", "bool", 0, true},
			{"IsTypedNull", "bool", 0, true},
			{"Reset", "void", 0, false},
			{"SetInt", "bool", 1, false, AnySetIntParameters},
			{"GetInt", "bool", 1, true, AnyGetIntParameters},
			{"SetString", "bool", 1, false, AnySetStringParameters},
			{"GetString", "bool", 1, true, AnyGetStringParameters},
			{"SetValue", "bool", 1, false, AnySetObjectParameters},
			{"GetValue", "bool", 1, true, AnyGetObjectParameters},
			{"SetWeakObject", "bool", 1, false, AnySetObjectParameters},
			{"SetStrongObject", "bool", 1, false, AnySetObjectParameters},
			{"GetObject", "bool", 1, true, AnyGetObjectParameters}};
		const EAnyOwnerState AnyOwner = ClassifyAnyOwner(
			"FAny", FAny::StaticStruct(), &GAnyFoundationOwnerMarker, sizeof(FAny));
		if (AnyOwner == EAnyOwnerState::Absent)
		{
			if (bVerifyExistingEngineOnly)
			{
				AnyFailureReason = TEXT("fany-existing-surface-missing");
			}
			else
			{
				FAngelscriptBinds Any = FAngelscriptBinds::ValueClass<FAny>("FAny", Flags);
				bAnyTypeRegistered = Any.GetTypeInfo() != nullptr;
				bAnyMethodsRegistered = bAnyTypeRegistered
					&& RegisterAnyMethods(Any, true)
					&& ValidateAnyTypeSurface(Any, AnyMethods, UE_ARRAY_COUNT(AnyMethods));
				if (bAnyTypeRegistered)
				{
					GManualAnyOwnerMarkers.Add(Any.GetTypeInfo(), &GAnyFoundationOwnerMarker);
				}
				AnyCollisionDecision = TEXT("register-fallback-owner");
			}
		}
		else if (AnyOwner == EAnyOwnerState::ReflectedFoundationOwner)
		{
			FAngelscriptBinds Any = FAngelscriptBinds::ExistingClass("FAny");
			bAnyTypeRegistered = Any.GetTypeInfo() != nullptr;
			bAnyMethodsRegistered = bAnyTypeRegistered
				&& (bVerifyExistingEngineOnly
					? true
					: RegisterAnyMethods(Any, false))
				&& ValidateAnyTypeSurface(Any, AnyMethods, UE_ARRAY_COUNT(AnyMethods));
			AnyCollisionDecision = TEXT("attach-existing-reflection-owner");
		}
		else if (AnyOwner == EAnyOwnerState::ManualFoundationOwner)
		{
			FAngelscriptBinds Any = FAngelscriptBinds::ExistingClass("FAny");
			bAnyTypeRegistered = Any.GetTypeInfo() != nullptr;
			bAnyMethodsRegistered = bAnyTypeRegistered
				&& ValidateAnyTypeSurface(Any, AnyMethods, UE_ARRAY_COUNT(AnyMethods));
			AnyCollisionDecision = TEXT("reuse-manual-foundation-owner");
		}
		else
		{
			AnyFailureReason = TEXT("fany-type-name-collision-existing-owner");
		}
		Capabilities.Add(MakeAnyCapability(
			TEXT("Foundation.FAny.v1"), TEXT("FAny"), TEXT("FAny"),
			TEXT("value-first;variant;buffer-sharedptr-weakobject-strongobject;native-invoke-unavailable"), TEXT("FAny"),
			bAnyTypeRegistered, bAnyMethodsRegistered,
			AnyFailureReason.IsEmpty() ? nullptr : *AnyFailureReason, AnyCollisionDecision));
		{
			const TCHAR* AnyKeys[] = {
				TEXT("Foundation.FAny.ValueModes.v1"),
				TEXT("Foundation.FAny.UObjectWeak.v1"),
				TEXT("Foundation.FAny.UObjectStrong.v1")};
			for (const TCHAR* Key : AnyKeys)
			{
				Capabilities.Add(MakeAnyCapability(
					Key, TEXT("FAny"), TEXT("FAny"),
					TEXT("value-first;variant;native-invoke-unavailable"), TEXT("FAny"),
					bAnyTypeRegistered, bAnyMethodsRegistered,
					AnyFailureReason.IsEmpty() ? nullptr : *AnyFailureReason, AnyCollisionDecision));
			}
		}
		// The type surface can be present before the UObject lifetime service has
		// installed its delegate/ticker.  Keep registration accounting truthful,
		// but do not advertise object modes until their runtime is ready.
		const FAnyObjectRuntime& ObjectRuntime = GetAnyObjectRuntime();
		for (FFoundationBindingCapability& Capability : Capabilities)
		{
			if (Capability.DependencyKey == TEXT("Foundation.FAny.UObjectWeak.v1")
				&& Capability.bRegistered && Capability.bValueUsable
				&& !ObjectRuntime.IsWeakLifecycleReady())
			{
				Capability.bValueUsable = false;
				Capability.bScriptUsable = false;
				Capability.Reason = TEXT("fany-uobject-runtime-not-ready");
			}
			else if (Capability.DependencyKey == TEXT("Foundation.FAny.UObjectStrong.v1")
				&& Capability.bRegistered && Capability.bValueUsable
				&& !ObjectRuntime.IsStrongLifecycleReady())
			{
				Capability.bValueUsable = false;
				Capability.bScriptUsable = false;
				Capability.Reason = TEXT("fany-strong-release-runtime-not-ready");
			}
		}
		return Capabilities;
	}

	TArray<FFoundationBindingCapability> RegisterNativeAnyBindings()
	{
		return RegisterNativeAnyBindingsInternal(false);
	}

	TArray<FFoundationBindingCapability> VerifyExistingNativeAnyBindings()
	{
		return RegisterNativeAnyBindingsInternal(true);
	}
}
