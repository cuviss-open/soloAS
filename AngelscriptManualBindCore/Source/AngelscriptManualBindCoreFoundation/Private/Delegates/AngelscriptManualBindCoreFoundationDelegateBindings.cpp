// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationBindings.h"
#include "AngelscriptManualBindCoreFoundationDelegateDescriptors.h"
#include "AngelscriptManualBindCoreFoundationDelegates.h"

#include "AngelscriptBinds.h"
#include "AngelscriptManager.h"
#include "AngelscriptManualBindCoreNativeDelegateProvider.h"

namespace AngelscriptAutoBind::Foundation
{
	namespace
	{
		bool GDelegateRegistrationAttempted = false;
		const void* GDelegateRegistrationEngine = nullptr;
		TArray<FFoundationBindingCapability> GDelegateCapabilities;
		TArray<FFoundationBindingCapability> GDelegatePendingCapabilities;
		uint64 GDelegatePendingEpoch = 0;

		struct FDelegateBinds
		{
			static void ConstructVoid(FNativeVoidDelegateValue* Address)
			{
				new (Address) FNativeVoidDelegateValue();
			}
			static void CopyVoid(FNativeVoidDelegateValue* Address, const FNativeVoidDelegateValue& Other)
			{
				new (Address) FNativeVoidDelegateValue(Other);
			}
			static void DestructVoid(FNativeVoidDelegateValue* Address)
			{
				Address->~FNativeVoidDelegateValue();
			}
			static FNativeVoidDelegateValue& AssignVoid(
				FNativeVoidDelegateValue& Value, const FNativeVoidDelegateValue& Other)
			{
				if (Value.IsCurrent() && Other.IsCurrent())
				{
					Value = Other;
				}
				return Value;
			}
			static bool IsBoundVoid(const FNativeVoidDelegateValue& Value)
			{
				return Value.IsBound();
			}
			static void ExecuteVoid(const FNativeVoidDelegateValue& Value)
			{
				Value.Execute();
			}
			static bool ExecuteIfBoundVoid(const FNativeVoidDelegateValue& Value)
			{
				return Value.ExecuteIfBound();
			}
			static void UnbindVoid(FNativeVoidDelegateValue& Value)
			{
				Value.Unbind();
			}

			static void ConstructVoidInt(FNativeVoidIntDelegateValue* Address)
			{
				new (Address) FNativeVoidIntDelegateValue();
			}
			static void CopyVoidInt(FNativeVoidIntDelegateValue* Address, const FNativeVoidIntDelegateValue& Other)
			{
				new (Address) FNativeVoidIntDelegateValue(Other);
			}
			static void DestructVoidInt(FNativeVoidIntDelegateValue* Address)
			{
				Address->~FNativeVoidIntDelegateValue();
			}
			static FNativeVoidIntDelegateValue& AssignVoidInt(
				FNativeVoidIntDelegateValue& Value, const FNativeVoidIntDelegateValue& Other)
			{
				if (Value.IsCurrent() && Other.IsCurrent())
				{
					Value = Other;
				}
				return Value;
			}
			static bool IsBoundVoidInt(const FNativeVoidIntDelegateValue& Value)
			{
				return Value.IsBound();
			}
			static void ExecuteVoidInt(const FNativeVoidIntDelegateValue& Value, int32 Argument)
			{
				Value.Execute(Argument);
			}
			static bool ExecuteIfBoundVoidInt(
				const FNativeVoidIntDelegateValue& Value, int32 Argument)
			{
				return Value.ExecuteIfBound(Argument);
			}
			static void UnbindVoidInt(FNativeVoidIntDelegateValue& Value)
			{
				Value.Unbind();
			}

			static void ConstructIntInt(FNativeIntIntDelegateValue* Address)
			{
				new (Address) FNativeIntIntDelegateValue();
			}
			static void CopyIntInt(FNativeIntIntDelegateValue* Address, const FNativeIntIntDelegateValue& Other)
			{
				new (Address) FNativeIntIntDelegateValue(Other);
			}
			static void DestructIntInt(FNativeIntIntDelegateValue* Address)
			{
				Address->~FNativeIntIntDelegateValue();
			}
			static FNativeIntIntDelegateValue& AssignIntInt(
				FNativeIntIntDelegateValue& Value, const FNativeIntIntDelegateValue& Other)
			{
				if (Value.IsCurrent() && Other.IsCurrent())
				{
					Value = Other;
				}
				return Value;
			}
			static bool IsBoundIntInt(const FNativeIntIntDelegateValue& Value)
			{
				return Value.IsBound();
			}
			static int32 ExecuteIntInt(const FNativeIntIntDelegateValue& Value, int32 Argument)
			{
				return Value.Execute(Argument);
			}
			static bool ExecuteIfBoundIntInt(
				const FNativeIntIntDelegateValue& Value, int32 Argument, int32& OutResult)
			{
				return Value.ExecuteIfBound(Argument, OutResult);
			}
			static bool TryExecuteIntInt(
				const FNativeIntIntDelegateValue& Value, int32 Argument, int32& OutResult)
			{
				return Value.TryExecute(Argument, OutResult);
			}
			static void UnbindIntInt(FNativeIntIntDelegateValue& Value)
			{
				Value.Unbind();
			}

			static void ConstructVoidMulticast(FNativeVoidMulticastDelegateValue* Address)
			{
				new (Address) FNativeVoidMulticastDelegateValue();
			}
			static void CopyVoidMulticast(
				FNativeVoidMulticastDelegateValue* Address,
				const FNativeVoidMulticastDelegateValue& Other)
			{
				new (Address) FNativeVoidMulticastDelegateValue(Other);
			}
			static void DestructVoidMulticast(FNativeVoidMulticastDelegateValue* Address)
			{
				Address->~FNativeVoidMulticastDelegateValue();
			}
			static FNativeVoidMulticastDelegateValue& AssignVoidMulticast(
				FNativeVoidMulticastDelegateValue& Value,
				const FNativeVoidMulticastDelegateValue& Other)
			{
				if (Value.IsCurrent() && Other.IsCurrent())
				{
					Value = Other;
				}
				return Value;
			}
			static bool IsBoundVoidMulticast(const FNativeVoidMulticastDelegateValue& Value)
			{
				return Value.IsBound();
			}
			static void BroadcastVoidMulticast(const FNativeVoidMulticastDelegateValue& Value)
			{
				Value.Broadcast();
			}
			static bool TryBroadcastVoidMulticast(const FNativeVoidMulticastDelegateValue& Value)
			{
				return Value.TryBroadcast();
			}
			static void ClearVoidMulticast(FNativeVoidMulticastDelegateValue& Value)
			{
				Value.Clear();
			}

			static void ConstructVoidIntMulticast(FNativeVoidIntMulticastDelegateValue* Address)
			{
				new (Address) FNativeVoidIntMulticastDelegateValue();
			}
			static void CopyVoidIntMulticast(
				FNativeVoidIntMulticastDelegateValue* Address,
				const FNativeVoidIntMulticastDelegateValue& Other)
			{
				new (Address) FNativeVoidIntMulticastDelegateValue(Other);
			}
			static void DestructVoidIntMulticast(FNativeVoidIntMulticastDelegateValue* Address)
			{
				Address->~FNativeVoidIntMulticastDelegateValue();
			}
			static FNativeVoidIntMulticastDelegateValue& AssignVoidIntMulticast(
				FNativeVoidIntMulticastDelegateValue& Value,
				const FNativeVoidIntMulticastDelegateValue& Other)
			{
				if (Value.IsCurrent() && Other.IsCurrent())
				{
					Value = Other;
				}
				return Value;
			}
			static bool IsBoundVoidIntMulticast(const FNativeVoidIntMulticastDelegateValue& Value)
			{
				return Value.IsBound();
			}
			static void BroadcastVoidIntMulticast(
				const FNativeVoidIntMulticastDelegateValue& Value, int32 Argument)
			{
				Value.Broadcast(Argument);
			}
			static bool TryBroadcastVoidIntMulticast(
				const FNativeVoidIntMulticastDelegateValue& Value, int32 Argument)
			{
				return Value.TryBroadcast(Argument);
			}
			static void ClearVoidIntMulticast(FNativeVoidIntMulticastDelegateValue& Value)
			{
				Value.Clear();
			}
		};

		bool PreflightDelegateType(
			const ANSICHAR* ScriptName,
			FString& OutFailureReason,
			FString& OutCollisionDecision)
		{
			const FNativeDelegateTypePreflight Preflight =
				PreflightNativeDelegateType(ScriptName);
			if (!Preflight.bAllowed)
			{
				OutFailureReason = Preflight.Reason;
				OutCollisionDecision = Preflight.CollisionDecision;
				return false;
			}
			OutFailureReason.Reset();
			OutCollisionDecision = Preflight.CollisionDecision;
			return true;
		}

		bool BindDelegateMethod(
			FAngelscriptBinds& Binds,
			FBindString Signature,
			FASBindFunctionPointers FunctionPointers)
		{
			const int32 FunctionId = Binds.Method(Signature, FunctionPointers);
			return FunctionId >= 0;
		}

		void FinishDelegateBehaviour(bool& bSuccess)
		{
			bSuccess &= FAngelscriptBinds::GetPreviousFunctionId() >= 0;
		}

		struct FExpectedDelegateParameter
		{
			const ANSICHAR* TypeDeclaration;
			asDWORD Flags;
		};

		const FExpectedDelegateParameter NativeUFunctionParameters[] = {
			{"UObject", asTM_NONE}, {"FName", asTM_INOUTREF | asTM_CONST}};
		const FExpectedDelegateParameter ScriptLambdaHandleParameters[] = {
			{"?", asTM_INREF | asTM_CONST}};
		const FExpectedDelegateParameter NativeHandleParameters[] = {
			{"FNativeDelegateHandle", asTM_INOUTREF | asTM_CONST}};

		struct FExpectedDelegateMethod
		{
			const ANSICHAR* Name;
			const ANSICHAR* ReturnTypeDeclaration;
			asDWORD ReturnFlags;
			const FExpectedDelegateParameter* Parameters;
			int32 ParameterCount;
			bool bReadOnly;
		};

		struct FExpectedDelegateBehaviour
		{
			asEBehaviours Behaviour;
			const ANSICHAR* ParameterTypeDeclaration;
			asDWORD ParameterFlags;
		};

		bool IsDelegatePrimitiveTypeId(int TypeId)
		{
			return TypeId >= asTYPEID_BOOL && TypeId <= asTYPEID_FLOAT64;
		}

		bool AreDelegateTypeAndFlagsEquivalent(
			int ExpectedTypeId,
			asDWORD ExpectedFlags,
			int ActualTypeId,
			asDWORD ActualFlags)
		{
			if (ExpectedTypeId != ActualTypeId)
			{
				return false;
			}
			const asDWORD ReferenceMask = asTM_INREF | asTM_OUTREF;
			if ((ExpectedFlags & ReferenceMask) != (ActualFlags & ReferenceMask))
			{
				return false;
			}
			if ((ExpectedFlags & ReferenceMask) != 0)
			{
				return ExpectedFlags == ActualFlags;
			}
			if (IsDelegatePrimitiveTypeId(ExpectedTypeId))
			{
				// UE-AS fork may retain a readonly marker for a by-value primitive. It
				// has no ABI effect; reference direction and reference constness
				// remain strict above.
				const asDWORD ConstMask = asTM_CONST;
				return (ExpectedFlags & ~ConstMask) == (ActualFlags & ~ConstMask);
			}
			return ExpectedFlags == ActualFlags;
		}

		FString DescribeExpectedDelegateParameters(
			asIScriptEngine* Engine,
			const FExpectedDelegateMethod& Expected)
		{
			FString Description;
			for (int32 Index = 0; Index < Expected.ParameterCount; ++Index)
			{
				const FExpectedDelegateParameter& Parameter = Expected.Parameters[Index];
				const int TypeId = Engine->GetTypeIdByDecl(Parameter.TypeDeclaration);
				Description += FString::Printf(
					TEXT("%s%d:%u"), Index == 0 ? TEXT("") : TEXT(","), TypeId, Parameter.Flags);
			}
			return Description;
		}

		FString DescribeDelegateCandidateParameters(asIScriptFunction* Candidate)
		{
			FString Description;
			for (asUINT Index = 0; Index < Candidate->GetParamCount(); ++Index)
			{
				int TypeId = -1;
				asDWORD Flags = 0;
				const int Result = Candidate->GetParam(Index, &TypeId, &Flags);
				Description += FString::Printf(
					TEXT("%s%d:%u%s"), Index == 0 ? TEXT("") : TEXT(","), TypeId, Flags,
					Result < 0 ? TEXT("(error)") : TEXT(""));
			}
			return Description;
		}

		void LogDelegateMethodSurfaceMismatch(
			asITypeInfo* TypeInfo,
			asIScriptEngine* Engine,
			const FExpectedDelegateMethod& Expected,
			int32 MatchCount)
		{
			const int ExpectedReturnTypeId = Engine->GetTypeIdByDecl(Expected.ReturnTypeDeclaration);
			const FString ExpectedParameters = DescribeExpectedDelegateParameters(Engine, Expected);
			const ANSICHAR* RawTypeName = TypeInfo->GetName();
			UE_LOG(LogTemp, Warning,
				TEXT("Foundation delegate method surface mismatch: type=%s method=%s matches=%d "
					"expectedReturnId=%d expectedReturnFlags=%u expectedReadOnly=%d "
					"expectedParamCount=%d expectedParams=[%s]"),
				ANSI_TO_TCHAR(RawTypeName == nullptr ? "<null>" : RawTypeName),
				ANSI_TO_TCHAR(Expected.Name), MatchCount, ExpectedReturnTypeId,
				Expected.ReturnFlags, Expected.bReadOnly ? 1 : 0, Expected.ParameterCount,
				*ExpectedParameters);

			int32 CandidateCount = 0;
			for (asUINT MethodIndex = 0; MethodIndex < TypeInfo->GetMethodCount(); ++MethodIndex)
			{
				asIScriptFunction* Candidate = TypeInfo->GetMethodByIndex(MethodIndex);
				if (Candidate == nullptr
					|| FCStringAnsi::Strcmp(Candidate->GetName(), Expected.Name) != 0
					|| Candidate->GetParamCount() != static_cast<asUINT>(Expected.ParameterCount))
				{
					continue;
				}
				++CandidateCount;
				asDWORD ReturnFlags = 0;
				const int ReturnTypeId = Candidate->GetReturnTypeId(&ReturnFlags);
				const FString ActualParameters = DescribeDelegateCandidateParameters(Candidate);
				UE_LOG(LogTemp, Warning,
					TEXT("Foundation delegate same-name candidate: type=%s method=%s "
						"funcType=%d objectEqual=%d objectPtr=%p returnId=%d returnFlags=%u "
						"readOnly=%d paramCount=%u params=[%s]"),
					ANSI_TO_TCHAR(RawTypeName == nullptr ? "<null>" : RawTypeName),
					ANSI_TO_TCHAR(Candidate->GetName()), static_cast<int32>(Candidate->GetFuncType()),
					Candidate->GetObjectType() == TypeInfo ? 1 : 0,
					static_cast<const void*>(Candidate->GetObjectType()), ReturnTypeId, ReturnFlags,
					Candidate->IsReadOnly() ? 1 : 0, Candidate->GetParamCount(), *ActualParameters);
			}
			if (CandidateCount == 0)
			{
				UE_LOG(LogTemp, Warning,
					TEXT("Foundation delegate same-name candidate enumeration: type=%s method=%s "
						"candidateCount=0"),
					ANSI_TO_TCHAR(RawTypeName == nullptr ? "<null>" : RawTypeName),
					ANSI_TO_TCHAR(Expected.Name));
			}
		}

		bool MatchesExpectedDelegateMethod(
			asIScriptFunction* Candidate,
			asITypeInfo* ExpectedObjectType,
			asIScriptEngine* Engine,
			const FExpectedDelegateMethod& Expected)
		{
			if (Candidate == nullptr || ExpectedObjectType == nullptr || Engine == nullptr
				|| Candidate->GetFuncType() != asFUNC_SYSTEM
				|| Candidate->GetObjectType() != ExpectedObjectType
				|| FCStringAnsi::Strcmp(Candidate->GetName(), Expected.Name) != 0
				|| Candidate->IsReadOnly() != Expected.bReadOnly
				|| Candidate->GetParamCount() != static_cast<asUINT>(Expected.ParameterCount))
			{
				return false;
			}

			const int ExpectedReturnTypeId = Engine->GetTypeIdByDecl(Expected.ReturnTypeDeclaration);
			if (ExpectedReturnTypeId < 0)
			{
				return false;
			}
			asDWORD ReturnFlags = 0;
			const int ActualReturnTypeId = Candidate->GetReturnTypeId(&ReturnFlags);
			if (!AreDelegateTypeAndFlagsEquivalent(
				ExpectedReturnTypeId, Expected.ReturnFlags,
				ActualReturnTypeId, ReturnFlags))
			{
				return false;
			}

			for (int32 Index = 0; Index < Expected.ParameterCount; ++Index)
			{
				const FExpectedDelegateParameter& ExpectedParameter = Expected.Parameters[Index];
				const bool bWildcard = FCStringAnsi::Strcmp(ExpectedParameter.TypeDeclaration, "?") == 0;
				const int ExpectedParameterTypeId = bWildcard ? -1 : Engine->GetTypeIdByDecl(ExpectedParameter.TypeDeclaration);
				if (ExpectedParameterTypeId < 0 && !bWildcard)
				{
					return false;
				}
				int ParameterTypeId = -1;
				asDWORD ParameterFlags = 0;
				if (Candidate->GetParam(Index, &ParameterTypeId, &ParameterFlags) < 0
					|| !AreDelegateTypeAndFlagsEquivalent(
						ExpectedParameterTypeId, ExpectedParameter.Flags,
						ParameterTypeId, ParameterFlags))
				{
					return false;
				}
			}
			return true;
		}

		bool MatchesExpectedDelegateBehaviour(
			asIScriptFunction* Candidate,
			asEBehaviours ActualBehaviour,
			asITypeInfo* ExpectedObjectType,
			asIScriptEngine* Engine,
			const FExpectedDelegateBehaviour& Expected)
		{
			if (Candidate == nullptr || ExpectedObjectType == nullptr || Engine == nullptr
				|| ActualBehaviour != Expected.Behaviour
				|| Candidate->GetFuncType() != asFUNC_SYSTEM
				|| Candidate->GetObjectType() != ExpectedObjectType
				|| Candidate->GetParamCount() != (Expected.ParameterTypeDeclaration != nullptr ? 1u : 0u))
			{
				return false;
			}
			asDWORD ReturnFlags = 0;
			if (Candidate->GetReturnTypeId(&ReturnFlags) != Engine->GetTypeIdByDecl("void")
				|| ReturnFlags != asTM_NONE)
			{
				return false;
			}
			if (Expected.ParameterTypeDeclaration == nullptr)
			{
				return true;
			}
			const int ExpectedTypeId = Engine->GetTypeIdByDecl(Expected.ParameterTypeDeclaration);
			int ActualTypeId = -1;
			asDWORD ActualFlags = 0;
			return ExpectedTypeId >= 0
				&& Candidate->GetParam(0, &ActualTypeId, &ActualFlags) >= 0
				&& AreDelegateTypeAndFlagsEquivalent(
					ExpectedTypeId, Expected.ParameterFlags, ActualTypeId, ActualFlags);
		}

		bool ValidateDelegateMethodSurface(
			FAngelscriptBinds& Binds,
			const FExpectedDelegateMethod* ExpectedMethods,
			int32 ExpectedMethodCount)
		{
			asITypeInfo* TypeInfo = Binds.GetTypeInfo();
			asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
			if (TypeInfo == nullptr || Engine == nullptr)
			{
				return false;
			}
			for (int32 ExpectedIndex = 0; ExpectedIndex < ExpectedMethodCount; ++ExpectedIndex)
			{
				const FExpectedDelegateMethod& Expected = ExpectedMethods[ExpectedIndex];
				int32 MatchCount = 0;
				for (asUINT MethodIndex = 0; MethodIndex < TypeInfo->GetMethodCount(); ++MethodIndex)
				{
					asIScriptFunction* Candidate = TypeInfo->GetMethodByIndex(MethodIndex);
					if (!MatchesExpectedDelegateMethod(Candidate, TypeInfo, Engine, Expected))
					{
						continue;
					}
					++MatchCount;
				}
				if (MatchCount != 1)
				{
					LogDelegateMethodSurfaceMismatch(TypeInfo, Engine, Expected, MatchCount);
					return false;
				}
			}
			return true;
		}

		bool RegisterVoid0(FString& OutFailureReason, FString& OutCollisionDecision)
		{
			if (!PreflightDelegateType("NativeDelegateVoid0_Native", OutFailureReason, OutCollisionDecision))
			{
				return false;
			}
			FBindFlags Flags;
			Flags.ExtraFlags |= asOBJ_APP_CLASS_CDAK;
			auto Binds = FAngelscriptBinds::ValueClass<FNativeVoidDelegateValue>(
				"NativeDelegateVoid0_Native", Flags);
			if (Binds.GetTypeInfo() == nullptr)
			{
				OutFailureReason = TEXT("native-delegate-value-class-registration-failed");
				return false;
			}
			bool bMethodSuccess = true;
			Binds.Constructor("void f()", FUNC_NOJIT(FDelegateBinds::ConstructVoid));
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.Constructor(
				"void f(const NativeDelegateVoid0_Native& Other)",
				FUNC_NOJIT(FDelegateBinds::CopyVoid));
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.Destructor("void f()", FUNC_NOJIT(FDelegateBinds::DestructVoid));
			FinishDelegateBehaviour(bMethodSuccess);
			bMethodSuccess &= BindDelegateMethod(Binds,
				"NativeDelegateVoid0_Native& opAssign(const NativeDelegateVoid0_Native& Other)",
				FUNC_NOJIT(FDelegateBinds::AssignVoid));
			bMethodSuccess &= BindDelegateMethod(Binds, "bool IsBound() const", FUNC_NOJIT(FDelegateBinds::IsBoundVoid));
			bMethodSuccess &= BindDelegateMethod(Binds, "void Execute() const", FUNC_NOJIT(FDelegateBinds::ExecuteVoid));
			bMethodSuccess &= BindDelegateMethod(Binds, "bool ExecuteIfBound() const", FUNC_NOJIT(FDelegateBinds::ExecuteIfBoundVoid));
			bMethodSuccess &= BindDelegateMethod(Binds, "void Unbind()", FUNC_NOJIT(FDelegateBinds::UnbindVoid));
			bMethodSuccess &= Binds.Method("FNativeDelegateHandle BindUFunction(UObject Object, const FName& Function)",
				[](FNativeVoidDelegateValue& Value, UObject* Object, const FName& Function) { return Value.BindUFunction(Object, Function); }) >= 0;
			bMethodSuccess &= Binds.Method("void Remove(const FNativeDelegateHandle& Handle)",
				[](FNativeVoidDelegateValue& Value, const FNativeDelegateHandle& Handle) { Value.Remove(Handle); }) >= 0;
			bMethodSuccess &= Binds.Method("void Unbind(const FNativeDelegateHandle& Handle)",
				[](FNativeVoidDelegateValue& Value, const FNativeDelegateHandle& Handle) { Value.Remove(Handle); }) >= 0;
			bMethodSuccess &= Binds.Method("void Clear()", [](FNativeVoidDelegateValue& Value) { Value.Unbind(); }) >= 0;
			static const FExpectedDelegateParameter AssignParameters[] = {
				{"NativeDelegateVoid0_Native", asTM_INOUTREF | asTM_CONST}
			};
			static const FExpectedDelegateMethod ExpectedMethods[] = {
				{"opAssign", "NativeDelegateVoid0_Native", asTM_INOUTREF, AssignParameters, 1, false},
				{"IsBound", "bool", asTM_NONE, nullptr, 0, true},
				{"Execute", "void", asTM_NONE, nullptr, 0, true},
				{"ExecuteIfBound", "bool", asTM_NONE, nullptr, 0, true},
				{"Unbind", "void", asTM_NONE, nullptr, 0, false},
				{"BindUFunction", "FNativeDelegateHandle", asTM_NONE, NativeUFunctionParameters, 2, false},
				{"Remove", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Remove", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Clear", "void", asTM_NONE, nullptr, 0, false}
			};
			Binds.GenericMethod("void Remove(const ?&in Handle)", RemoveNativeLambdaHandle, nullptr);
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.GenericMethod("void Unbind(const ?&in Handle)", RemoveNativeLambdaHandle, nullptr);
			FinishDelegateBehaviour(bMethodSuccess);
			bMethodSuccess &= ValidateDelegateMethodSurface(
				Binds, ExpectedMethods, UE_ARRAY_COUNT(ExpectedMethods));
			if (!bMethodSuccess)
			{
				OutFailureReason = TEXT("native-delegate-method-registration-failed");
				return false;
			}
			RegisterNativeDelegateProviderType(Binds.GetTypeInfo(), 0);
			return true;
		}

		bool RegisterVoid1(FString& OutFailureReason, FString& OutCollisionDecision)
		{
			if (!PreflightDelegateType("NativeDelegateVoid1_Native", OutFailureReason, OutCollisionDecision))
			{
				return false;
			}
			FBindFlags Flags;
			Flags.ExtraFlags |= asOBJ_APP_CLASS_CDAK;
			auto Binds = FAngelscriptBinds::ValueClass<FNativeVoidIntDelegateValue>(
				"NativeDelegateVoid1_Native", Flags);
			if (Binds.GetTypeInfo() == nullptr)
			{
				OutFailureReason = TEXT("native-delegate-value-class-registration-failed");
				return false;
			}
			bool bMethodSuccess = true;
			Binds.Constructor("void f()", FUNC_NOJIT(FDelegateBinds::ConstructVoidInt));
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.Constructor(
				"void f(const NativeDelegateVoid1_Native& Other)",
				FUNC_NOJIT(FDelegateBinds::CopyVoidInt));
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.Destructor("void f()", FUNC_NOJIT(FDelegateBinds::DestructVoidInt));
			FinishDelegateBehaviour(bMethodSuccess);
			bMethodSuccess &= BindDelegateMethod(Binds,
				"NativeDelegateVoid1_Native& opAssign(const NativeDelegateVoid1_Native& Other)",
				FUNC_NOJIT(FDelegateBinds::AssignVoidInt));
			bMethodSuccess &= BindDelegateMethod(Binds, "bool IsBound() const", FUNC_NOJIT(FDelegateBinds::IsBoundVoidInt));
			bMethodSuccess &= BindDelegateMethod(Binds, "void Execute(int Value) const", FUNC_NOJIT(FDelegateBinds::ExecuteVoidInt));
			bMethodSuccess &= BindDelegateMethod(Binds, "bool ExecuteIfBound(int Value) const", FUNC_NOJIT(FDelegateBinds::ExecuteIfBoundVoidInt));
			bMethodSuccess &= BindDelegateMethod(Binds, "void Unbind()", FUNC_NOJIT(FDelegateBinds::UnbindVoidInt));
			bMethodSuccess &= Binds.Method("FNativeDelegateHandle BindUFunction(UObject Object, const FName& Function)",
				[](FNativeVoidIntDelegateValue& Value, UObject* Object, const FName& Function) { return Value.BindUFunction(Object, Function); }) >= 0;
			bMethodSuccess &= Binds.Method("void Remove(const FNativeDelegateHandle& Handle)",
				[](FNativeVoidIntDelegateValue& Value, const FNativeDelegateHandle& Handle) { Value.Remove(Handle); }) >= 0;
			bMethodSuccess &= Binds.Method("void Unbind(const FNativeDelegateHandle& Handle)",
				[](FNativeVoidIntDelegateValue& Value, const FNativeDelegateHandle& Handle) { Value.Remove(Handle); }) >= 0;
			bMethodSuccess &= Binds.Method("void Clear()", [](FNativeVoidIntDelegateValue& Value) { Value.Unbind(); }) >= 0;
			static const FExpectedDelegateParameter AssignParameters[] = {
				{"NativeDelegateVoid1_Native", asTM_INOUTREF | asTM_CONST}
			};
			static const FExpectedDelegateParameter IntParameters[] = {
				{"int", asTM_NONE}
			};
			static const FExpectedDelegateMethod ExpectedMethods[] = {
				{"opAssign", "NativeDelegateVoid1_Native", asTM_INOUTREF, AssignParameters, 1, false},
				{"IsBound", "bool", asTM_NONE, nullptr, 0, true},
				{"Execute", "void", asTM_NONE, IntParameters, 1, true},
				{"ExecuteIfBound", "bool", asTM_NONE, IntParameters, 1, true},
				{"Unbind", "void", asTM_NONE, nullptr, 0, false},
				{"BindUFunction", "FNativeDelegateHandle", asTM_NONE, NativeUFunctionParameters, 2, false},
				{"Remove", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Remove", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Clear", "void", asTM_NONE, nullptr, 0, false}
			};
			Binds.GenericMethod("void Remove(const ?&in Handle)", RemoveNativeLambdaHandle, nullptr);
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.GenericMethod("void Unbind(const ?&in Handle)", RemoveNativeLambdaHandle, nullptr);
			FinishDelegateBehaviour(bMethodSuccess);
			bMethodSuccess &= ValidateDelegateMethodSurface(
				Binds, ExpectedMethods, UE_ARRAY_COUNT(ExpectedMethods));
			if (!bMethodSuccess)
			{
				OutFailureReason = TEXT("native-delegate-method-registration-failed");
				return false;
			}
			RegisterNativeDelegateProviderType(Binds.GetTypeInfo(), 1);
			return true;
		}

		bool RegisterInt1(FString& OutFailureReason, FString& OutCollisionDecision)
		{
			if (!PreflightDelegateType("NativeDelegateInt1_Native", OutFailureReason, OutCollisionDecision))
			{
				return false;
			}
			FBindFlags Flags;
			Flags.ExtraFlags |= asOBJ_APP_CLASS_CDAK;
			auto Binds = FAngelscriptBinds::ValueClass<FNativeIntIntDelegateValue>(
				"NativeDelegateInt1_Native", Flags);
			if (Binds.GetTypeInfo() == nullptr)
			{
				OutFailureReason = TEXT("native-delegate-value-class-registration-failed");
				return false;
			}
			bool bMethodSuccess = true;
			Binds.Constructor("void f()", FUNC_NOJIT(FDelegateBinds::ConstructIntInt));
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.Constructor(
				"void f(const NativeDelegateInt1_Native& Other)",
				FUNC_NOJIT(FDelegateBinds::CopyIntInt));
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.Destructor("void f()", FUNC_NOJIT(FDelegateBinds::DestructIntInt));
			FinishDelegateBehaviour(bMethodSuccess);
			bMethodSuccess &= BindDelegateMethod(Binds,
				"NativeDelegateInt1_Native& opAssign(const NativeDelegateInt1_Native& Other)",
				FUNC_NOJIT(FDelegateBinds::AssignIntInt));
			bMethodSuccess &= BindDelegateMethod(Binds, "bool IsBound() const", FUNC_NOJIT(FDelegateBinds::IsBoundIntInt));
			bMethodSuccess &= BindDelegateMethod(Binds, "int Execute(int Value) const", FUNC_NOJIT(FDelegateBinds::ExecuteIntInt));
			bMethodSuccess &= BindDelegateMethod(Binds,
				"bool ExecuteIfBound(int Value, int&out OutResult) const",
				FUNC_NOJIT(FDelegateBinds::ExecuteIfBoundIntInt));
			bMethodSuccess &= BindDelegateMethod(Binds,
				"bool TryExecute(int Value, int&out OutResult) const",
				FUNC_NOJIT(FDelegateBinds::TryExecuteIntInt));
			bMethodSuccess &= BindDelegateMethod(Binds, "void Unbind()", FUNC_NOJIT(FDelegateBinds::UnbindIntInt));
			bMethodSuccess &= Binds.Method("FNativeDelegateHandle BindUFunction(UObject Object, const FName& Function)",
				[](FNativeIntIntDelegateValue& Value, UObject* Object, const FName& Function) { return Value.BindUFunction(Object, Function); }) >= 0;
			bMethodSuccess &= Binds.Method("void Remove(const FNativeDelegateHandle& Handle)",
				[](FNativeIntIntDelegateValue& Value, const FNativeDelegateHandle& Handle) { Value.Remove(Handle); }) >= 0;
			bMethodSuccess &= Binds.Method("void Unbind(const FNativeDelegateHandle& Handle)",
				[](FNativeIntIntDelegateValue& Value, const FNativeDelegateHandle& Handle) { Value.Remove(Handle); }) >= 0;
			bMethodSuccess &= Binds.Method("void Clear()", [](FNativeIntIntDelegateValue& Value) { Value.Unbind(); }) >= 0;
			static const FExpectedDelegateParameter AssignParameters[] = {
				{"NativeDelegateInt1_Native", asTM_INOUTREF | asTM_CONST}
			};
			static const FExpectedDelegateParameter IntParameters[] = {
				{"int", asTM_NONE}
			};
			static const FExpectedDelegateParameter IntOutParameters[] = {
				{"int", asTM_NONE}, {"int", asTM_OUTREF}
			};
			static const FExpectedDelegateMethod ExpectedMethods[] = {
				{"opAssign", "NativeDelegateInt1_Native", asTM_INOUTREF, AssignParameters, 1, false},
				{"IsBound", "bool", asTM_NONE, nullptr, 0, true},
				{"Execute", "int", asTM_NONE, IntParameters, 1, true},
				{"ExecuteIfBound", "bool", asTM_NONE, IntOutParameters, 2, true},
				{"TryExecute", "bool", asTM_NONE, IntOutParameters, 2, true},
				{"Unbind", "void", asTM_NONE, nullptr, 0, false},
				{"BindUFunction", "FNativeDelegateHandle", asTM_NONE, NativeUFunctionParameters, 2, false},
				{"Remove", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Remove", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Clear", "void", asTM_NONE, nullptr, 0, false}
			};
			Binds.GenericMethod("void Remove(const ?&in Handle)", RemoveNativeLambdaHandle, nullptr);
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.GenericMethod("void Unbind(const ?&in Handle)", RemoveNativeLambdaHandle, nullptr);
			FinishDelegateBehaviour(bMethodSuccess);
			bMethodSuccess &= ValidateDelegateMethodSurface(
				Binds, ExpectedMethods, UE_ARRAY_COUNT(ExpectedMethods));
			if (!bMethodSuccess)
			{
				OutFailureReason = TEXT("native-delegate-method-registration-failed");
				return false;
			}
			RegisterNativeDelegateProviderType(Binds.GetTypeInfo(), 2);
			return true;
		}

		bool RegisterMulticast0(FString& OutFailureReason, FString& OutCollisionDecision)
		{
			if (!PreflightDelegateType("NativeDelegateVoid0_NativeMulticast", OutFailureReason, OutCollisionDecision))
			{
				return false;
			}
			FBindFlags Flags;
			Flags.ExtraFlags |= asOBJ_APP_CLASS_CDAK;
			auto Binds = FAngelscriptBinds::ValueClass<FNativeVoidMulticastDelegateValue>(
				"NativeDelegateVoid0_NativeMulticast", Flags);
			if (Binds.GetTypeInfo() == nullptr)
			{
				OutFailureReason = TEXT("native-delegate-value-class-registration-failed");
				return false;
			}
			bool bMethodSuccess = true;
			Binds.Constructor("void f()", FUNC_NOJIT(FDelegateBinds::ConstructVoidMulticast));
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.Constructor(
				"void f(const NativeDelegateVoid0_NativeMulticast& Other)",
				FUNC_NOJIT(FDelegateBinds::CopyVoidMulticast));
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.Destructor("void f()", FUNC_NOJIT(FDelegateBinds::DestructVoidMulticast));
			FinishDelegateBehaviour(bMethodSuccess);
			bMethodSuccess &= BindDelegateMethod(Binds,
				"NativeDelegateVoid0_NativeMulticast& opAssign(const NativeDelegateVoid0_NativeMulticast& Other)",
				FUNC_NOJIT(FDelegateBinds::AssignVoidMulticast));
			bMethodSuccess &= BindDelegateMethod(Binds, "bool IsBound() const", FUNC_NOJIT(FDelegateBinds::IsBoundVoidMulticast));
			bMethodSuccess &= BindDelegateMethod(Binds, "bool TryBroadcast() const", FUNC_NOJIT(FDelegateBinds::TryBroadcastVoidMulticast));
			bMethodSuccess &= BindDelegateMethod(Binds, "void Broadcast() const", FUNC_NOJIT(FDelegateBinds::BroadcastVoidMulticast));
			bMethodSuccess &= BindDelegateMethod(Binds, "void Clear()", FUNC_NOJIT(FDelegateBinds::ClearVoidMulticast));
			bMethodSuccess &= Binds.Method("FNativeDelegateHandle AddUFunction(UObject Object, const FName& Function)",
				[](FNativeVoidMulticastDelegateValue& Value, UObject* Object, const FName& Function) { return Value.AddUFunction(Object, Function); }) >= 0;
			bMethodSuccess &= Binds.Method("void Remove(const FNativeDelegateHandle& Handle)",
				[](FNativeVoidMulticastDelegateValue& Value, const FNativeDelegateHandle& Handle) { Value.Remove(Handle); }) >= 0;
			static const FExpectedDelegateParameter AssignParameters[] = {
				{"NativeDelegateVoid0_NativeMulticast", asTM_INOUTREF | asTM_CONST}
			};
			static const FExpectedDelegateMethod ExpectedMethods[] = {
				{"opAssign", "NativeDelegateVoid0_NativeMulticast", asTM_INOUTREF, AssignParameters, 1, false},
				{"IsBound", "bool", asTM_NONE, nullptr, 0, true},
				{"TryBroadcast", "bool", asTM_NONE, nullptr, 0, true},
				{"Broadcast", "void", asTM_NONE, nullptr, 0, true},
				{"Clear", "void", asTM_NONE, nullptr, 0, false},
				{"AddUFunction", "FNativeDelegateHandle", asTM_NONE, NativeUFunctionParameters, 2, false},
				{"Remove", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Remove", "void", asTM_NONE, NativeHandleParameters, 1, false}
			};
			Binds.GenericMethod("void Remove(const ?&in Handle)", RemoveNativeLambdaHandle, nullptr);
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.GenericMethod("void Unbind(const ?&in Handle)", RemoveNativeLambdaHandle, nullptr);
			FinishDelegateBehaviour(bMethodSuccess);
			bMethodSuccess &= ValidateDelegateMethodSurface(
				Binds, ExpectedMethods, UE_ARRAY_COUNT(ExpectedMethods));
			if (!bMethodSuccess)
			{
				OutFailureReason = TEXT("native-delegate-method-registration-failed");
				return false;
			}
			RegisterNativeDelegateProviderType(Binds.GetTypeInfo(), 3);
			return true;
		}

		bool RegisterMulticast1(FString& OutFailureReason, FString& OutCollisionDecision)
		{
			if (!PreflightDelegateType("NativeDelegateVoid1_NativeMulticast", OutFailureReason, OutCollisionDecision))
			{
				return false;
			}
			FBindFlags Flags;
			Flags.ExtraFlags |= asOBJ_APP_CLASS_CDAK;
			auto Binds = FAngelscriptBinds::ValueClass<FNativeVoidIntMulticastDelegateValue>(
				"NativeDelegateVoid1_NativeMulticast", Flags);
			if (Binds.GetTypeInfo() == nullptr)
			{
				OutFailureReason = TEXT("native-delegate-value-class-registration-failed");
				return false;
			}
			bool bMethodSuccess = true;
			Binds.Constructor("void f()", FUNC_NOJIT(FDelegateBinds::ConstructVoidIntMulticast));
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.Constructor(
				"void f(const NativeDelegateVoid1_NativeMulticast& Other)",
				FUNC_NOJIT(FDelegateBinds::CopyVoidIntMulticast));
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.Destructor("void f()", FUNC_NOJIT(FDelegateBinds::DestructVoidIntMulticast));
			FinishDelegateBehaviour(bMethodSuccess);
			bMethodSuccess &= BindDelegateMethod(Binds,
				"NativeDelegateVoid1_NativeMulticast& opAssign(const NativeDelegateVoid1_NativeMulticast& Other)",
				FUNC_NOJIT(FDelegateBinds::AssignVoidIntMulticast));
			bMethodSuccess &= BindDelegateMethod(Binds, "bool IsBound() const", FUNC_NOJIT(FDelegateBinds::IsBoundVoidIntMulticast));
			bMethodSuccess &= BindDelegateMethod(Binds,
				"bool TryBroadcast(int Value) const",
				FUNC_NOJIT(FDelegateBinds::TryBroadcastVoidIntMulticast));
			bMethodSuccess &= BindDelegateMethod(Binds,
				"void Broadcast(int Value) const",
				FUNC_NOJIT(FDelegateBinds::BroadcastVoidIntMulticast));
			bMethodSuccess &= BindDelegateMethod(Binds, "void Clear()", FUNC_NOJIT(FDelegateBinds::ClearVoidIntMulticast));
			bMethodSuccess &= Binds.Method("FNativeDelegateHandle AddUFunction(UObject Object, const FName& Function)",
				[](FNativeVoidIntMulticastDelegateValue& Value, UObject* Object, const FName& Function) { return Value.AddUFunction(Object, Function); }) >= 0;
			bMethodSuccess &= Binds.Method("void Remove(const FNativeDelegateHandle& Handle)",
				[](FNativeVoidIntMulticastDelegateValue& Value, const FNativeDelegateHandle& Handle) { Value.Remove(Handle); }) >= 0;
			static const FExpectedDelegateParameter AssignParameters[] = {
				{"NativeDelegateVoid1_NativeMulticast", asTM_INOUTREF | asTM_CONST}
			};
			static const FExpectedDelegateParameter IntParameters[] = {
				{"int", asTM_NONE}
			};
			static const FExpectedDelegateMethod ExpectedMethods[] = {
				{"opAssign", "NativeDelegateVoid1_NativeMulticast", asTM_INOUTREF, AssignParameters, 1, false},
				{"IsBound", "bool", asTM_NONE, nullptr, 0, true},
				{"TryBroadcast", "bool", asTM_NONE, IntParameters, 1, true},
				{"Broadcast", "void", asTM_NONE, IntParameters, 1, true},
				{"Clear", "void", asTM_NONE, nullptr, 0, false},
				{"AddUFunction", "FNativeDelegateHandle", asTM_NONE, NativeUFunctionParameters, 2, false},
				{"Remove", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Remove", "void", asTM_NONE, NativeHandleParameters, 1, false}
			};
			Binds.GenericMethod("void Remove(const ?&in Handle)", RemoveNativeLambdaHandle, nullptr);
			FinishDelegateBehaviour(bMethodSuccess);
			Binds.GenericMethod("void Unbind(const ?&in Handle)", RemoveNativeLambdaHandle, nullptr);
			FinishDelegateBehaviour(bMethodSuccess);
			bMethodSuccess &= ValidateDelegateMethodSurface(
				Binds, ExpectedMethods, UE_ARRAY_COUNT(ExpectedMethods));
			if (!bMethodSuccess)
			{
				OutFailureReason = TEXT("native-delegate-method-registration-failed");
				return false;
			}
			RegisterNativeDelegateProviderType(Binds.GetTypeInfo(), 4);
			return true;
		}

		FFoundationBindingCapability MakeCapability(
			const FNativeDelegateDescriptor& Descriptor,
			bool bRegistered,
			const FString& FailureReason,
			const FString& CollisionDecision)
		{
			FFoundationBindingCapability Capability;
			Capability.DependencyKey = Descriptor.DependencyKey;
			Capability.Family = Descriptor.Kind == ENativeDelegateKind::Multicast
				? TEXT("native-multicast-delegate") : TEXT("native-single-delegate");
			Capability.bRegistered = bRegistered;
			Capability.bValueUsable = bRegistered;
			Capability.bNativeInvokeUsable = bRegistered;
			Capability.bScriptUsable = bRegistered;
			Capability.bScriptCallbackAvailable = bRegistered;
			Capability.ScriptName = Descriptor.ScriptName;
			Capability.CanonicalSignature = Descriptor.CanonicalScriptSignature;
			Capability.Fingerprint = Descriptor.StableFingerprint;
			Capability.Origin = TEXT("foundation");
			Capability.OwnerModule = Descriptor.OwnerModule;
			Capability.RegisteredEpoch = bRegistered ? GetRuntimeEpoch() : 0;
			Capability.CollisionDecision = CollisionDecision;
			Capability.Reason = bRegistered
				? TEXT("native-delegate-script-callback-unavailable")
				: (FailureReason.IsEmpty() ? TEXT("native-delegate-registration-failed") : FailureReason);
			return Capability;
		}

		const FNativeDelegateDescriptor& DescriptorFor(const TCHAR* ScriptName)
		{
			const FNativeDelegateDescriptor* Descriptor =
				GetNativeDelegateDescriptors().FindByPredicate(
					[ScriptName](const FNativeDelegateDescriptor& Candidate)
					{
						return Candidate.ScriptName == ScriptName;
					});
			check(Descriptor != nullptr);
			return *Descriptor;
		}

		bool HasExistingDelegateSurface(
			asITypeInfo* TypeInfo,
			asIScriptEngine* Engine,
			const FExpectedDelegateMethod* ExpectedMethods,
			int32 ExpectedMethodCount,
			const FExpectedDelegateBehaviour* ExpectedBehaviours,
			int32 ExpectedBehaviourCount)
		{
			if (TypeInfo == nullptr || Engine == nullptr
				|| ExpectedMethods == nullptr || ExpectedBehaviours == nullptr
				|| TypeInfo->GetMethodCount() != static_cast<asUINT>(ExpectedMethodCount)
				|| TypeInfo->GetBehaviourCount() != static_cast<asUINT>(ExpectedBehaviourCount))
			{
				return false;
			}
			for (int32 ExpectedIndex = 0; ExpectedIndex < ExpectedMethodCount; ++ExpectedIndex)
			{
				int32 MatchCount = 0;
				for (asUINT Index = 0; Index < TypeInfo->GetMethodCount(); ++Index)
				{
					MatchCount += MatchesExpectedDelegateMethod(
						TypeInfo->GetMethodByIndex(Index), TypeInfo, Engine,
						ExpectedMethods[ExpectedIndex]) ? 1 : 0;
				}
				if (MatchCount != 1)
				{
					return false;
				}
			}
			for (int32 ExpectedIndex = 0; ExpectedIndex < ExpectedBehaviourCount; ++ExpectedIndex)
			{
				int32 MatchCount = 0;
				for (asUINT Index = 0; Index < TypeInfo->GetBehaviourCount(); ++Index)
				{
					asEBehaviours Behaviour = asBEHAVE_CONSTRUCT;
					asIScriptFunction* Candidate = TypeInfo->GetBehaviourByIndex(Index, &Behaviour);
					MatchCount += MatchesExpectedDelegateBehaviour(
						Candidate, Behaviour,
						TypeInfo, Engine, ExpectedBehaviours[ExpectedIndex]) ? 1 : 0;
				}
				if (MatchCount != 1)
				{
					return false;
				}
			}
			return true;
		}

		TArray<FFoundationBindingCapability> VerifyExistingNativeDelegateBindingsInternal()
		{
			TArray<FFoundationBindingCapability> Capabilities;
			const TArray<FNativeDelegateDescriptor>& Descriptors = GetNativeDelegateDescriptors();
			Capabilities.Reserve(Descriptors.Num());
			asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
			static const FExpectedDelegateParameter Void0AssignParameters[] = {
				{"NativeDelegateVoid0_Native", asTM_INOUTREF | asTM_CONST}};
			static const FExpectedDelegateMethod Void0Methods[] = {
				{"opAssign", "NativeDelegateVoid0_Native", asTM_INOUTREF, Void0AssignParameters, 1, false},
				{"IsBound", "bool", asTM_NONE, nullptr, 0, true},
				{"Execute", "void", asTM_NONE, nullptr, 0, true},
				{"ExecuteIfBound", "bool", asTM_NONE, nullptr, 0, true},
				{"Unbind", "void", asTM_NONE, nullptr, 0, false},
				{"BindUFunction", "FNativeDelegateHandle", asTM_NONE, NativeUFunctionParameters, 2, false},
				{"Remove", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Remove", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Clear", "void", asTM_NONE, nullptr, 0, false}};
			static const FExpectedDelegateParameter Void1AssignParameters[] = {
				{"NativeDelegateVoid1_Native", asTM_INOUTREF | asTM_CONST}};
			static const FExpectedDelegateParameter Void1IntParameters[] = {
				{"int", asTM_NONE}};
			static const FExpectedDelegateMethod Void1Methods[] = {
				{"opAssign", "NativeDelegateVoid1_Native", asTM_INOUTREF, Void1AssignParameters, 1, false},
				{"IsBound", "bool", asTM_NONE, nullptr, 0, true},
				{"Execute", "void", asTM_NONE, Void1IntParameters, 1, true},
				{"ExecuteIfBound", "bool", asTM_NONE, Void1IntParameters, 1, true},
				{"Unbind", "void", asTM_NONE, nullptr, 0, false},
				{"BindUFunction", "FNativeDelegateHandle", asTM_NONE, NativeUFunctionParameters, 2, false},
				{"Remove", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Remove", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Clear", "void", asTM_NONE, nullptr, 0, false}};
			static const FExpectedDelegateParameter Int1AssignParameters[] = {
				{"NativeDelegateInt1_Native", asTM_INOUTREF | asTM_CONST}};
			static const FExpectedDelegateParameter Int1Parameters[] = {
				{"int", asTM_NONE}};
			static const FExpectedDelegateParameter Int1OutParameters[] = {
				{"int", asTM_NONE}, {"int", asTM_OUTREF}};
			static const FExpectedDelegateMethod Int1Methods[] = {
				{"opAssign", "NativeDelegateInt1_Native", asTM_INOUTREF, Int1AssignParameters, 1, false},
				{"IsBound", "bool", asTM_NONE, nullptr, 0, true},
				{"Execute", "int", asTM_NONE, Int1Parameters, 1, true},
				{"ExecuteIfBound", "bool", asTM_NONE, Int1OutParameters, 2, true},
				{"TryExecute", "bool", asTM_NONE, Int1OutParameters, 2, true},
				{"Unbind", "void", asTM_NONE, nullptr, 0, false},
				{"BindUFunction", "FNativeDelegateHandle", asTM_NONE, NativeUFunctionParameters, 2, false},
				{"Remove", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Remove", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, NativeHandleParameters, 1, false},
				{"Clear", "void", asTM_NONE, nullptr, 0, false}};
			static const FExpectedDelegateParameter Multicast0AssignParameters[] = {
				{"NativeDelegateVoid0_NativeMulticast", asTM_INOUTREF | asTM_CONST}};
			static const FExpectedDelegateMethod Multicast0Methods[] = {
				{"opAssign", "NativeDelegateVoid0_NativeMulticast", asTM_INOUTREF, Multicast0AssignParameters, 1, false},
				{"IsBound", "bool", asTM_NONE, nullptr, 0, true},
				{"TryBroadcast", "bool", asTM_NONE, nullptr, 0, true},
				{"Broadcast", "void", asTM_NONE, nullptr, 0, true},
				{"Clear", "void", asTM_NONE, nullptr, 0, false},
				{"AddUFunction", "FNativeDelegateHandle", asTM_NONE, NativeUFunctionParameters, 2, false},
				{"Remove", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Remove", "void", asTM_NONE, NativeHandleParameters, 1, false}};
			static const FExpectedDelegateParameter Multicast1AssignParameters[] = {
				{"NativeDelegateVoid1_NativeMulticast", asTM_INOUTREF | asTM_CONST}};
			static const FExpectedDelegateParameter Multicast1IntParameters[] = {
				{"int", asTM_NONE}};
			static const FExpectedDelegateMethod Multicast1Methods[] = {
				{"opAssign", "NativeDelegateVoid1_NativeMulticast", asTM_INOUTREF, Multicast1AssignParameters, 1, false},
				{"IsBound", "bool", asTM_NONE, nullptr, 0, true},
				{"TryBroadcast", "bool", asTM_NONE, Multicast1IntParameters, 1, true},
				{"Broadcast", "void", asTM_NONE, Multicast1IntParameters, 1, true},
				{"Clear", "void", asTM_NONE, nullptr, 0, false},
				{"AddUFunction", "FNativeDelegateHandle", asTM_NONE, NativeUFunctionParameters, 2, false},
				{"Remove", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Unbind", "void", asTM_NONE, ScriptLambdaHandleParameters, 1, false},
				{"Remove", "void", asTM_NONE, NativeHandleParameters, 1, false}};
			static const FExpectedDelegateBehaviour Void0Behaviours[] = {
				{asBEHAVE_CONSTRUCT, nullptr, asTM_NONE},
				{asBEHAVE_CONSTRUCT, "NativeDelegateVoid0_Native", asTM_INOUTREF | asTM_CONST},
				{asBEHAVE_DESTRUCT, nullptr, asTM_NONE}};
			static const FExpectedDelegateBehaviour Void1Behaviours[] = {
				{asBEHAVE_CONSTRUCT, nullptr, asTM_NONE},
				{asBEHAVE_CONSTRUCT, "NativeDelegateVoid1_Native", asTM_INOUTREF | asTM_CONST},
				{asBEHAVE_DESTRUCT, nullptr, asTM_NONE}};
			static const FExpectedDelegateBehaviour Int1Behaviours[] = {
				{asBEHAVE_CONSTRUCT, nullptr, asTM_NONE},
				{asBEHAVE_CONSTRUCT, "NativeDelegateInt1_Native", asTM_INOUTREF | asTM_CONST},
				{asBEHAVE_DESTRUCT, nullptr, asTM_NONE}};
			static const FExpectedDelegateBehaviour Multicast0Behaviours[] = {
				{asBEHAVE_CONSTRUCT, nullptr, asTM_NONE},
				{asBEHAVE_CONSTRUCT, "NativeDelegateVoid0_NativeMulticast", asTM_INOUTREF | asTM_CONST},
				{asBEHAVE_DESTRUCT, nullptr, asTM_NONE}};
			static const FExpectedDelegateBehaviour Multicast1Behaviours[] = {
				{asBEHAVE_CONSTRUCT, nullptr, asTM_NONE},
				{asBEHAVE_CONSTRUCT, "NativeDelegateVoid1_NativeMulticast", asTM_INOUTREF | asTM_CONST},
				{asBEHAVE_DESTRUCT, nullptr, asTM_NONE}};
			static const FExpectedDelegateMethod* MethodSurfaces[] = {
				Void0Methods, Void1Methods, Int1Methods, Multicast0Methods, Multicast1Methods};
			static const int32 MethodSurfaceCounts[] = {
				UE_ARRAY_COUNT(Void0Methods), UE_ARRAY_COUNT(Void1Methods), UE_ARRAY_COUNT(Int1Methods),
				UE_ARRAY_COUNT(Multicast0Methods), UE_ARRAY_COUNT(Multicast1Methods)};
			static const FExpectedDelegateBehaviour* BehaviourSurfaces[] = {
				Void0Behaviours, Void1Behaviours, Int1Behaviours, Multicast0Behaviours, Multicast1Behaviours};

			for (int32 Index = 0; Index < Descriptors.Num(); ++Index)
			{
				const FNativeDelegateDescriptor& Descriptor = Descriptors[Index];
				asITypeInfo* TypeInfo = Engine != nullptr
					? Engine->GetTypeInfoByName(TCHAR_TO_ANSI(*Descriptor.ScriptName)) : nullptr;
				const bool bPreviouslyRegistered = GDelegateCapabilities.IsValidIndex(Index)
					&& GDelegateCapabilities[Index].bRegistered;
				const bool bValid = bPreviouslyRegistered
					&& Index < UE_ARRAY_COUNT(MethodSurfaces)
					&& HasExistingDelegateSurface(
						TypeInfo, Engine, MethodSurfaces[Index], MethodSurfaceCounts[Index],
						BehaviourSurfaces[Index], 3);
				if (bValid)
				{
					FFoundationBindingCapability Capability = GDelegateCapabilities[Index];
					Capability.RegisteredEpoch = GetRuntimeEpoch();
					Capabilities.Add(MoveTemp(Capability));
				}
				else
				{
					Capabilities.Add(MakeCapability(
						Descriptor, false,
						TEXT("native-delegate-existing-surface-invalid"),
						TEXT("reject-existing-foundation-surface")));
				}
			}
			GDelegatePendingCapabilities = MoveTemp(Capabilities);
			GDelegatePendingEpoch = GetRuntimeEpoch();
			return GDelegatePendingCapabilities;
		}
	}

	void CommitNativeDelegateBindingEpoch(uint64 Epoch)
	{
		if (GDelegatePendingEpoch == Epoch)
		{
			GDelegateCapabilities = MoveTemp(GDelegatePendingCapabilities);
			GDelegatePendingEpoch = 0;
			StartNativeDelegateProvider();
		}
	}

	void DiscardNativeDelegateBindingPass()
	{
		GDelegatePendingCapabilities.Reset();
		GDelegatePendingEpoch = 0;
		// Pending capabilities are transactional; ValueClass registration is not.
		// Preserve the attempted-engine latch even when no capability has ever
		// committed so failed parent finalization cannot retry type registration.
	}

	TArray<FFoundationBindingCapability> VerifyExistingNativeDelegateBindings()
	{
		return VerifyExistingNativeDelegateBindingsInternal();
	}

	TArray<FFoundationBindingCapability> RegisterNativeDelegateBindings()
	{
		TArray<FFoundationBindingCapability> Capabilities;
		if (!IsInGameThread())
		{
			return Capabilities;
		}
		if (GDelegateRegistrationAttempted)
		{
			const void* CurrentEngine = static_cast<const void*>(
				FAngelscriptManager::Get().GetScriptEngine());
			if (CurrentEngine == GDelegateRegistrationEngine)
			{
				if (GDelegateCapabilities.IsEmpty()
					&& GDelegatePendingEpoch == GetRuntimeEpoch()
					&& !GDelegatePendingCapabilities.IsEmpty())
				{
					// The initial Foundation transaction has registered this immutable
					// surface but has not committed its shared ledger yet. Keep that
					// provisional evidence until the parent either finalizes or rejects
					// the pass; no committed snapshot exists to re-observe against.
					return GDelegatePendingCapabilities;
				}
				// Existing types/methods are immutable for this Runtime engine. Never
				// trust a same-epoch pending cache: another registration can still have
				// changed the observable method/behavior surface after it was observed.
				return VerifyExistingNativeDelegateBindingsInternal();
			}
			// Never expose a capability record from a previous engine. Foundation's
			// main registration gate rejects engine replacement, but this helper is
			// also directly exercised by automation and must fail closed on its own.
			return Capabilities;
		}
		GDelegateRegistrationAttempted = true;
		GDelegateRegistrationEngine = static_cast<const void*>(
			FAngelscriptManager::Get().GetScriptEngine());
		FBindFlags HandleFlags;
		HandleFlags.ExtraFlags |= asOBJ_APP_CLASS_CDAK;
		auto HandleBinds = FAngelscriptBinds::ValueClass<FNativeDelegateHandle>("FNativeDelegateHandle", HandleFlags);
		HandleBinds.Constructor("void f()", [](FNativeDelegateHandle* Address) { new (Address) FNativeDelegateHandle(); });
		HandleBinds.Constructor("void f(const FNativeDelegateHandle& Other)",
			[](FNativeDelegateHandle* Address, const FNativeDelegateHandle& Other) { new (Address) FNativeDelegateHandle(Other); });
		HandleBinds.Destructor("void f()", [](FNativeDelegateHandle* Address) { Address->~FNativeDelegateHandle(); });
		HandleBinds.Method("FNativeDelegateHandle& opAssign(const FNativeDelegateHandle& Other)",
			[](FNativeDelegateHandle& Value, const FNativeDelegateHandle& Other) -> FNativeDelegateHandle& { Value = Other; return Value; });
		Capabilities.Reserve(5);
		{
			const FNativeDelegateDescriptor& Descriptor = DescriptorFor(TEXT("NativeDelegateVoid0_Native"));
			FString FailureReason;
			FString CollisionDecision;
			const bool bRegistered = RegisterVoid0(FailureReason, CollisionDecision);
			Capabilities.Add(MakeCapability(Descriptor, bRegistered, FailureReason, CollisionDecision));
		}
		{
			const FNativeDelegateDescriptor& Descriptor = DescriptorFor(TEXT("NativeDelegateVoid1_Native"));
			FString FailureReason;
			FString CollisionDecision;
			const bool bRegistered = RegisterVoid1(FailureReason, CollisionDecision);
			Capabilities.Add(MakeCapability(Descriptor, bRegistered, FailureReason, CollisionDecision));
		}
		{
			const FNativeDelegateDescriptor& Descriptor = DescriptorFor(TEXT("NativeDelegateInt1_Native"));
			FString FailureReason;
			FString CollisionDecision;
			const bool bRegistered = RegisterInt1(FailureReason, CollisionDecision);
			Capabilities.Add(MakeCapability(Descriptor, bRegistered, FailureReason, CollisionDecision));
		}
		{
			const FNativeDelegateDescriptor& Descriptor = DescriptorFor(TEXT("NativeDelegateVoid0_NativeMulticast"));
			FString FailureReason;
			FString CollisionDecision;
			const bool bRegistered = RegisterMulticast0(FailureReason, CollisionDecision);
			Capabilities.Add(MakeCapability(Descriptor, bRegistered, FailureReason, CollisionDecision));
		}
		{
			const FNativeDelegateDescriptor& Descriptor = DescriptorFor(TEXT("NativeDelegateVoid1_NativeMulticast"));
			FString FailureReason;
			FString CollisionDecision;
			const bool bRegistered = RegisterMulticast1(FailureReason, CollisionDecision);
			Capabilities.Add(MakeCapability(Descriptor, bRegistered, FailureReason, CollisionDecision));
		}
		GDelegatePendingCapabilities = MoveTemp(Capabilities);
		GDelegatePendingEpoch = GetRuntimeEpoch();
		return GDelegatePendingCapabilities;
	}
}
