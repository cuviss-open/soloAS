// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationTypes.h"
#include "AngelscriptManualBindCoreFoundationOperations.h"

#include "AngelscriptInclude.h"
#include "AngelscriptManager.h"
#include "AngelscriptSettings.h"
#include "AngelscriptType.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#include <limits>

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindFoundationRuntime, Log, All);

namespace AngelscriptAutoBind::Foundation
{
	namespace
	{
		uint64 GCurrentEpoch = 0;
		asIScriptEngine* GCurrentEngine = nullptr;
		TMap<int32, FTypeSnapshot> GTypeCache;

		uint32 EpochLow(uint64 Epoch)
		{
			return static_cast<uint32>(Epoch & 0xFFFFFFFFull);
		}

		asIScriptEngine* GetInitializedEngine()
		{
			if (!IsInGameThread() || !FAngelscriptManager::IsInitialized())
			{
				return nullptr;
			}
			FAngelscriptManager& Manager = FAngelscriptManager::Get();
			if (Manager.bUsedPrecompiledDataForPreprocessor && !FAngelscriptManager::bScriptDevelopmentMode)
			{
				static bool bReportedUnavailable = false;
				if (!bReportedUnavailable)
				{
					bReportedUnavailable = true;
					UE_LOG(LogAngelscriptAutoBindFoundationRuntime, Warning,
						TEXT("Foundation live type queries disabled after precompiled cache load: compile surface is not retained by this core; restore after A05. Native bindings remain registered."));
				}
				return nullptr;
			}
			return Manager.GetScriptEngine();
		}

		asIScriptEngine* GetReadyEngine()
		{
			asIScriptEngine* Engine = GetInitializedEngine();
			return Engine != nullptr && Engine == GCurrentEngine ? Engine : nullptr;
		}

		bool HasReadyEpoch()
		{
			return GCurrentEpoch != 0;
		}

		bool IsPrimitiveTypeId(int32 TypeId)
		{
			return TypeId >= asTYPEID_VOID && TypeId <= asTYPEID_LAST_PRIMITIVE;
		}

		bool IsScriptSingleton(const TSharedPtr<FAngelscriptType>& Type)
		{
			return Type.IsValid()
				&& (Type == FAngelscriptType::GetScriptObject()
					|| Type == FAngelscriptType::GetScriptEnum()
					|| Type == FAngelscriptType::GetScriptStruct()
					|| Type == FAngelscriptType::GetScriptDelegate()
					|| Type == FAngelscriptType::GetScriptMulticastDelegate());
		}

		FString TypeDeclaration(asIScriptEngine* Engine, int32 TypeId)
		{
			if (Engine == nullptr || TypeId < 0)
			{
				return FString();
			}
			if (TypeId == asTYPEID_FLOAT32 || TypeId == asTYPEID_FLOAT64)
			{
				const bool bConfiguredFloatIsFloat64 =
					GetDefault<UAngelscriptSettings>()->bScriptFloatIsFloat64;
				const bool bEngineFloatIsFloat64 =
					Engine->GetEngineProperty(asEP_FLOAT_IS_FLOAT64) != 0;
				if (bConfiguredFloatIsFloat64 != bEngineFloatIsFloat64)
				{
					return FString();
				}
				// UE-AS fork rejects bare "float" in the engine-level app-interface parser.
				// Verify the width with an unambiguous protocol spelling, then return
				// the configuration-selected script spelling without creating a module.
				const TCHAR* WidthProbe = TypeId == asTYPEID_FLOAT32
					? TEXT("float32")
					: TEXT("float64");
				if (Engine->GetTypeIdByDecl(TCHAR_TO_UTF8(WidthProbe)) != TypeId)
				{
					return FString();
				}
				const TCHAR* Candidate = TypeId == asTYPEID_FLOAT32
					? (bConfiguredFloatIsFloat64 ? TEXT("float32") : TEXT("float"))
					: (bConfiguredFloatIsFloat64 ? TEXT("float") : TEXT("float64"));
				return FString(Candidate);
			}
			const char* Declaration = Engine->GetTypeDeclaration(TypeId, true);
			return Declaration != nullptr ? UTF8_TO_TCHAR(Declaration) : FString();
		}

		int32 ResolveTypeIdByDeclaration(asIScriptEngine* Engine, const FString& Declaration)
		{
			if (Engine == nullptr || Declaration.IsEmpty())
			{
				return asINVALID_TYPE;
			}
			const int32 DirectTypeId = Engine->GetTypeIdByDecl(TCHAR_TO_UTF8(*Declaration));
			if (DirectTypeId >= 0)
			{
				return DirectTypeId;
			}
			if (Declaration == TypeDeclaration(Engine, asTYPEID_FLOAT32))
			{
				return asTYPEID_FLOAT32;
			}
			if (Declaration == TypeDeclaration(Engine, asTYPEID_FLOAT64))
			{
				return asTYPEID_FLOAT64;
			}
			return asINVALID_TYPE;
		}

		bool IsTokenCurrent(const FTypeToken& Token)
		{
			return Token.IsValid() && Token.Epoch == EpochLow(GCurrentEpoch);
		}

		FTypeToken MakeToken(asIScriptEngine* Engine, asITypeInfo* TypeInfo)
		{
			FTypeToken Token;
			if (Engine == nullptr || TypeInfo == nullptr)
			{
				return Token;
			}
			Token.TypeId = TypeInfo->GetTypeId();
			Token.Epoch = EpochLow(GCurrentEpoch);
			const FString Canonical = TypeDeclaration(Engine, Token.TypeId);
			if (Token.TypeId < 0 || Canonical.IsEmpty()
				|| ResolveTypeIdByDeclaration(Engine, Canonical) != Token.TypeId)
			{
				Token = FTypeToken();
			}
			return Token;
		}

		FTypeSnapshot BuildSnapshot(asIScriptEngine* Engine, int32 TypeId, const FString& Requested)
		{
			FTypeSnapshot Snapshot;
			Snapshot.RequestedDeclaration = Requested;
			Snapshot.TypeId = TypeId;
			Snapshot.CanonicalDeclaration = TypeDeclaration(Engine, TypeId);
			Snapshot.Token = FTypeToken{TypeId, EpochLow(GCurrentEpoch)};
			if (Engine == nullptr)
			{
				Snapshot.Status = EFoundationQueryStatus::RuntimeNotReady;
				return Snapshot;
			}
			if (TypeId < 0 || Snapshot.CanonicalDeclaration.IsEmpty())
			{
				Snapshot.Status = EFoundationQueryStatus::Unknown;
				Snapshot.Token = FTypeToken();
				return Snapshot;
			}
			if (ResolveTypeIdByDeclaration(Engine, Snapshot.CanonicalDeclaration) != TypeId)
			{
				Snapshot.Status = EFoundationQueryStatus::Unknown;
				Snapshot.Token = FTypeToken();
				return Snapshot;
			}

			asITypeInfo* TypeInfo = Engine->GetTypeInfoById(TypeId);
			const bool bPrimitive = IsPrimitiveTypeId(TypeId);
			Snapshot.bIsPrimitive = bPrimitive;
			FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(TypeId);
			Snapshot.bIsPOD = bPrimitive;
			if (Usage.Type.IsValid())
			{
				Snapshot.bIsPOD = bPrimitive || !Usage.NeedCopy();
				Snapshot.bCanCreateProperty = Usage.CanCreateProperty();
			}
			if (TypeInfo != nullptr)
			{
				Snapshot.bHasRuntimeTypeInfo = true;
				Snapshot.bHasUserData = TypeInfo->GetUserData() != nullptr;
				if (!Usage.Type.IsValid())
				{
					Snapshot.Status = bPrimitive
						? EFoundationQueryStatus::Ready
						: EFoundationQueryStatus::NoAngelscriptType;
					Snapshot.bIsScriptType = false;
					Snapshot.ValueSize = static_cast<int32>(TypeInfo->GetSize());
					return Snapshot;
				}
				asITypeInfo* ScriptType = Usage.Type->GetAngelscriptTypeInfo(Usage);
				Snapshot.bIsScriptType = !bPrimitive && ScriptType != nullptr && IsScriptSingleton(Usage.Type);
				Snapshot.ValueSize = Usage.GetValueSize();
				Snapshot.Status = EFoundationQueryStatus::Ready;
				return Snapshot;
			}

			if (bPrimitive)
			{
				Snapshot.Status = EFoundationQueryStatus::Ready;
				Snapshot.ValueSize = Engine->GetSizeOfPrimitiveType(TypeId);
				return Snapshot;
			}
			Snapshot.Status = EFoundationQueryStatus::NoTypeInfo;
			return Snapshot;
		}

		bool FillSnapshotFromId(asIScriptEngine* Engine, int32 TypeId, const FString& Requested, FTypeSnapshot& Out)
		{
			if (const FTypeSnapshot* Cached = GTypeCache.Find(TypeId))
			{
				Out = *Cached;
				Out.RequestedDeclaration = Requested;
				return Out.Status == EFoundationQueryStatus::Ready
					|| Out.Status == EFoundationQueryStatus::NoTypeInfo
					|| Out.Status == EFoundationQueryStatus::NoAngelscriptType;
			}
			Out = BuildSnapshot(Engine, TypeId, Requested);
			if (Out.Status != EFoundationQueryStatus::Unknown)
			{
				GTypeCache.Add(TypeId, Out);
			}
			return Out.Status == EFoundationQueryStatus::Ready
				|| Out.Status == EFoundationQueryStatus::NoTypeInfo
				|| Out.Status == EFoundationQueryStatus::NoAngelscriptType;
		}

		bool ResolveInfo(asIScriptEngine* Engine, const FTypeToken& Token, asITypeInfo*& OutInfo)
		{
			OutInfo = nullptr;
			if (!IsInGameThread() || !IsTokenCurrent(Token) || Engine == nullptr)
			{
				return false;
			}
			OutInfo = Engine->GetTypeInfoById(Token.TypeId);
			return OutInfo != nullptr;
		}

		void SortTokens(asIScriptEngine* Engine, TArray<FTypeToken>& Tokens)
		{
			Tokens.Sort([Engine](const FTypeToken& Left, const FTypeToken& Right)
			{
				const FString LeftDeclaration = TypeDeclaration(Engine, Left.TypeId);
				const FString RightDeclaration = TypeDeclaration(Engine, Right.TypeId);
				if (LeftDeclaration != RightDeclaration)
				{
					return LeftDeclaration < RightDeclaration;
				}
				return Left.TypeId < Right.TypeId;
			});
		}

		void AddTypeInfoToken(asIScriptEngine* Engine, asITypeInfo* Info, TSet<int32>& Seen, TArray<FTypeToken>& Out)
		{
			if (Info == nullptr)
			{
				return;
			}
			const int32 TypeId = Info->GetTypeId();
			if (TypeId < 0 || Seen.Contains(TypeId))
			{
				return;
			}
			FTypeToken Token = MakeToken(Engine, Info);
			if (Token.IsValid())
			{
				Seen.Add(TypeId);
				Out.Add(MoveTemp(Token));
			}
		}

		void AddReflectionToken(asIScriptEngine* Engine, UStruct* Struct, TSet<int32>& Seen, TArray<FTypeToken>& Out)
		{
			if (Engine == nullptr || Struct == nullptr)
			{
				return;
			}
			FAngelscriptTypeUsage Usage;
			if (UClass* Class = Cast<UClass>(Struct))
			{
				Usage = FAngelscriptTypeUsage::FromClass(Class);
			}
			else if (UScriptStruct* ScriptStruct = Cast<UScriptStruct>(Struct))
			{
				Usage = FAngelscriptTypeUsage::FromStruct(ScriptStruct);
			}
			else
			{
				return;
			}
			if (!Usage.Type.IsValid())
			{
				return;
			}
			const FString Declaration = Usage.GetAngelscriptDeclaration();
			const int32 TypeId = ResolveTypeIdByDeclaration(Engine, Declaration);
			if (TypeId < 0 || Seen.Contains(TypeId))
			{
				return;
			}
			const FString Canonical = TypeDeclaration(Engine, TypeId);
			if (Canonical.IsEmpty() || ResolveTypeIdByDeclaration(Engine, Canonical) != TypeId)
			{
				return;
			}
			Seen.Add(TypeId);
			Out.Add(FTypeToken{TypeId, EpochLow(GCurrentEpoch)});
		}

		void AddReflectionInterfaces(asIScriptEngine* Engine, UClass* Class, TSet<int32>& Seen, TArray<FTypeToken>& Out)
		{
			TSet<UClass*> VisitedClasses;
			for (UClass* Current = Class; Current != nullptr; Current = Current->GetSuperClass())
			{
				if (VisitedClasses.Contains(Current))
				{
					continue;
				}
				VisitedClasses.Add(Current);
				TArray<UClass*> Pending;
				for (const FImplementedInterface& Implemented : Current->Interfaces)
				{
					if (Implemented.Class != nullptr)
					{
						Pending.Add(Implemented.Class);
					}
				}
				while (Pending.Num() > 0)
				{
					UClass* Interface = Pending.Pop(EAllowShrinking::No);
					if (Interface == nullptr || VisitedClasses.Contains(Interface))
					{
						continue;
					}
					VisitedClasses.Add(Interface);
					AddReflectionToken(Engine, Interface, Seen, Out);
					for (const FImplementedInterface& Parent : Interface->Interfaces)
					{
						if (Parent.Class != nullptr && !VisitedClasses.Contains(Parent.Class))
						{
							Pending.Add(Parent.Class);
						}
					}
				}
			}
		}
	}

	bool BeginRuntimeEpoch(uint64 Epoch)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		asIScriptEngine* Engine = GetInitializedEngine();
		if (Epoch == 0 || Engine == nullptr)
		{
			return false;
		}
		if (Epoch == GCurrentEpoch)
		{
			return Engine == GCurrentEngine;
		}
		if (GCurrentEpoch != 0 && Epoch < GCurrentEpoch)
		{
			return false;
		}
		GCurrentEpoch = Epoch;
		GCurrentEngine = Engine;
		GTypeCache.Empty();
		return true;
	}

	uint64 GetRuntimeEpoch()
	{
		return IsInGameThread() ? GCurrentEpoch : 0;
	}

	uint32 GetRuntimeEpochLow()
	{
		return IsInGameThread() ? EpochLow(GCurrentEpoch) : 0;
	}

	FRuntimeEpochToken GetCurrentRuntimeEpochToken()
	{
		return IsInGameThread() ? FRuntimeEpochToken{GCurrentEpoch} : FRuntimeEpochToken();
	}

	bool IsCurrentRuntimeEpoch(const FRuntimeEpochToken& Token)
	{
		return IsInGameThread() && Token.IsValid() && Token.Epoch == GCurrentEpoch;
	}

	FString GetTokenDeclaration(const FTypeToken& Token)
	{
		asIScriptEngine* Engine = GetReadyEngine();
		if (Engine == nullptr || !IsTokenCurrent(Token))
		{
			return FString();
		}
		return TypeDeclaration(Engine, Token.TypeId);
	}

	bool ResolveTypeByDeclaration(const FString& Declaration, FTypeSnapshot& OutSnapshot)
	{
		OutSnapshot = FTypeSnapshot();
		if (Declaration.IsEmpty())
		{
			OutSnapshot.Status = EFoundationQueryStatus::Invalid;
			return false;
		}
		asIScriptEngine* Engine = GetReadyEngine();
		if (Engine == nullptr || !HasReadyEpoch())
		{
			OutSnapshot.Status = IsInGameThread()
				? EFoundationQueryStatus::RuntimeNotReady
				: EFoundationQueryStatus::Unsupported;
			return false;
		}
		const int32 TypeId = ResolveTypeIdByDeclaration(Engine, Declaration);
		if (TypeId < 0)
		{
			OutSnapshot.Status = EFoundationQueryStatus::Unknown;
			OutSnapshot.RequestedDeclaration = Declaration;
			return false;
		}
		return FillSnapshotFromId(Engine, TypeId, Declaration, OutSnapshot);
	}

	bool ResolveTypeById(int32 TypeId, FTypeSnapshot& OutSnapshot)
	{
		OutSnapshot = FTypeSnapshot();
		OutSnapshot.TypeId = TypeId;
		if (!IsInGameThread())
		{
			OutSnapshot.Status = EFoundationQueryStatus::Unsupported;
			return false;
		}
		if (TypeId < 0)
		{
			OutSnapshot.Status = EFoundationQueryStatus::Invalid;
			return false;
		}
		asIScriptEngine* Engine = GetReadyEngine();
		if (Engine == nullptr || !HasReadyEpoch())
		{
			OutSnapshot.Status = EFoundationQueryStatus::RuntimeNotReady;
			return false;
		}
		const FString Declaration = TypeDeclaration(Engine, TypeId);
		if (Declaration.IsEmpty())
		{
			OutSnapshot.Status = EFoundationQueryStatus::Unknown;
			return false;
		}
		return FillSnapshotFromId(Engine, TypeId, Declaration, OutSnapshot);
	}

	bool ResolveTypeByToken(const FTypeToken& Token, FTypeSnapshot& OutSnapshot)
	{
		OutSnapshot = FTypeSnapshot();
		if (!Token.IsValid())
		{
			OutSnapshot.Status = EFoundationQueryStatus::Invalid;
			return false;
		}
		if (!IsInGameThread())
		{
			OutSnapshot.Status = EFoundationQueryStatus::Unsupported;
			OutSnapshot.Token = Token;
			return false;
		}
		if (Token.Epoch != EpochLow(GCurrentEpoch))
		{
			OutSnapshot.Status = EFoundationQueryStatus::StaleEpoch;
			OutSnapshot.Token = Token;
			return false;
		}
		asIScriptEngine* Engine = GetReadyEngine();
		if (Engine == nullptr || !HasReadyEpoch())
		{
			OutSnapshot.Status = IsInGameThread()
				? EFoundationQueryStatus::RuntimeNotReady
				: EFoundationQueryStatus::Unsupported;
			OutSnapshot.Token = Token;
			return false;
		}
		return FillSnapshotFromId(Engine, Token.TypeId, TypeDeclaration(Engine, Token.TypeId), OutSnapshot);
	}

	bool ResolveTypeByUStruct(const UStruct* Struct, FTypeSnapshot& OutSnapshot)
	{
		OutSnapshot = FTypeSnapshot();
		if (Struct == nullptr)
		{
			OutSnapshot.Status = EFoundationQueryStatus::Invalid;
			return false;
		}
		if (!IsInGameThread())
		{
			OutSnapshot.Status = EFoundationQueryStatus::Unsupported;
			return false;
		}
		asIScriptEngine* Engine = GetReadyEngine();
		if (Engine == nullptr || !HasReadyEpoch())
		{
			OutSnapshot.Status = EFoundationQueryStatus::RuntimeNotReady;
			return false;
		}
		FAngelscriptTypeUsage Usage;
		if (const UClass* Class = Cast<UClass>(Struct))
		{
			Usage = FAngelscriptTypeUsage::FromClass(const_cast<UClass*>(Class));
		}
		else if (const UScriptStruct* ScriptStruct = Cast<UScriptStruct>(Struct))
		{
			Usage = FAngelscriptTypeUsage::FromStruct(const_cast<UScriptStruct*>(ScriptStruct));
		}
		if (!Usage.Type.IsValid())
		{
			OutSnapshot.Status = EFoundationQueryStatus::NoAngelscriptType;
			return false;
		}
		const FString Declaration = Usage.GetAngelscriptDeclaration();
		const int32 TypeId = ResolveTypeIdByDeclaration(Engine, Declaration);
		if (TypeId < 0)
		{
			OutSnapshot.RequestedDeclaration = Declaration;
			OutSnapshot.Status = EFoundationQueryStatus::Unknown;
			return false;
		}
		return FillSnapshotFromId(Engine, TypeId, Declaration, OutSnapshot);
	}

	bool TryGetUClass(const FTypeToken& Token, UClass*& OutClass)
	{
		OutClass = nullptr;
		asIScriptEngine* Engine = GetReadyEngine();
		asITypeInfo* Info = nullptr;
		if (!ResolveInfo(Engine, Token, Info))
		{
			return false;
		}
		FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(Token.TypeId);
		if (!Usage.Type.IsValid())
		{
			return false;
		}
		OutClass = Usage.GetClass();
		return OutClass != nullptr;
	}

	bool TryGetUStruct(const FTypeToken& Token, UStruct*& OutStruct)
	{
		OutStruct = nullptr;
		asIScriptEngine* Engine = GetReadyEngine();
		asITypeInfo* Info = nullptr;
		if (!ResolveInfo(Engine, Token, Info))
		{
			return false;
		}
		FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(Token.TypeId);
		if (!Usage.Type.IsValid())
		{
			return false;
		}
		OutStruct = Usage.GetUnrealStruct();
		return OutStruct != nullptr;
	}

	ETypeRelation QueryTypeRelation(const FTypeToken& Left, const FTypeToken& Right)
	{
		if (!Left.IsValid() || !Right.IsValid())
		{
			return ETypeRelation::Unknown;
		}
		if (!IsInGameThread())
		{
			return ETypeRelation::Unknown;
		}
		if (Left.Epoch != EpochLow(GCurrentEpoch) || Right.Epoch != EpochLow(GCurrentEpoch))
		{
			return ETypeRelation::Stale;
		}
		asIScriptEngine* Engine = GetReadyEngine();
		if (Engine == nullptr || !HasReadyEpoch())
		{
			return ETypeRelation::Unknown;
		}
		if (Left.TypeId == Right.TypeId)
		{
			return ETypeRelation::Same;
		}
		if (IsPrimitiveTypeId(Left.TypeId) && IsPrimitiveTypeId(Right.TypeId))
		{
			return ETypeRelation::NotRelated;
		}
		FAngelscriptTypeUsage LeftUsage = FAngelscriptTypeUsage::FromTypeId(Left.TypeId);
		FAngelscriptTypeUsage RightUsage = FAngelscriptTypeUsage::FromTypeId(Right.TypeId);
		UClass* LeftClass = LeftUsage.Type.IsValid() ? LeftUsage.GetClass() : nullptr;
		UClass* RightClass = RightUsage.Type.IsValid() ? RightUsage.GetClass() : nullptr;
		UStruct* LeftStruct = LeftUsage.Type.IsValid() ? LeftUsage.GetUnrealStruct() : nullptr;
		UStruct* RightStruct = RightUsage.Type.IsValid() ? RightUsage.GetUnrealStruct() : nullptr;
		if (LeftClass != nullptr && RightClass != nullptr)
		{
			if (LeftClass->IsChildOf(RightClass))
			{
				return ETypeRelation::Derived;
			}
			if (RightClass->HasAnyClassFlags(CLASS_Interface)
				&& LeftClass->ImplementsInterface(RightClass))
			{
				return ETypeRelation::Implements;
			}
		}
		else if (LeftStruct != nullptr && RightStruct != nullptr && LeftStruct->IsChildOf(RightStruct))
		{
			return ETypeRelation::Derived;
		}
		asITypeInfo* LeftInfo = nullptr;
		asITypeInfo* RightInfo = nullptr;
		if (!ResolveInfo(Engine, Left, LeftInfo) || !ResolveInfo(Engine, Right, RightInfo))
		{
			return ETypeRelation::Unknown;
		}
		if (LeftInfo->DerivesFrom(RightInfo))
		{
			return ETypeRelation::Derived;
		}
		if (LeftInfo->Implements(RightInfo))
		{
			return ETypeRelation::Implements;
		}
		return ETypeRelation::NotRelated;
	}

	bool GetBaseTypes(const FTypeToken& Token, TArray<FTypeToken>& OutTypes)
	{
		OutTypes.Reset();
		asIScriptEngine* Engine = GetReadyEngine();
		asITypeInfo* Info = nullptr;
		if (!ResolveInfo(Engine, Token, Info))
		{
			return false;
		}
		TSet<int32> Seen;
		FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(Token.TypeId);
		if (Usage.Type.IsValid())
		{
			if (UClass* Class = Usage.GetClass())
			{
				for (UClass* BaseClass = Class->GetSuperClass(); BaseClass != nullptr; BaseClass = BaseClass->GetSuperClass())
				{
					AddReflectionToken(Engine, BaseClass, Seen, OutTypes);
				}
			}
			else if (UScriptStruct* Struct = Cast<UScriptStruct>(Usage.GetUnrealStruct()))
			{
				for (UStruct* BaseStruct = Struct->GetSuperStruct(); BaseStruct != nullptr; BaseStruct = BaseStruct->GetSuperStruct())
				{
					AddReflectionToken(Engine, BaseStruct, Seen, OutTypes);
				}
			}
		}
		for (asITypeInfo* Base = Info->GetBaseType(); Base != nullptr; Base = Base->GetBaseType())
		{
			AddTypeInfoToken(Engine, Base, Seen, OutTypes);
		}
		SortTokens(Engine, OutTypes);
		return true;
	}

	bool GetInterfaceTypes(const FTypeToken& Token, TArray<FTypeToken>& OutTypes)
	{
		OutTypes.Reset();
		asIScriptEngine* Engine = GetReadyEngine();
		asITypeInfo* Info = nullptr;
		if (!ResolveInfo(Engine, Token, Info))
		{
			return false;
		}
		TSet<int32> Seen;
		FAngelscriptTypeUsage ReflectionUsage = FAngelscriptTypeUsage::FromTypeId(Token.TypeId);
		if (ReflectionUsage.Type.IsValid())
		{
			if (UClass* Class = ReflectionUsage.GetClass())
			{
				AddReflectionInterfaces(Engine, Class, Seen, OutTypes);
			}
		}
		TSet<int32> Queued;
		TArray<asITypeInfo*> Pending;
		for (asITypeInfo* Base = Info; Base != nullptr; Base = Base->GetBaseType())
		{
			const int32 BaseTypeId = Base->GetTypeId();
			if (!Queued.Contains(BaseTypeId))
			{
				Queued.Add(BaseTypeId);
				Pending.Add(Base);
			}
		}
		while (Pending.Num() > 0)
		{
			asITypeInfo* Current = Pending.Pop(EAllowShrinking::No);
			for (asUINT Index = 0; Index < Current->GetInterfaceCount(); ++Index)
			{
				asITypeInfo* Interface = Current->GetInterface(Index);
				AddTypeInfoToken(Engine, Interface, Seen, OutTypes);
				if (Interface != nullptr && !Queued.Contains(Interface->GetTypeId()))
				{
					Queued.Add(Interface->GetTypeId());
					Pending.Add(Interface);
				}
			}
		}
		SortTokens(Engine, OutTypes);
		return true;
	}

	bool GetDerivedTypes(const FTypeToken& Token, TArray<FTypeToken>& OutTypes)
	{
		OutTypes.Reset();
		asIScriptEngine* Engine = GetReadyEngine();
		asITypeInfo* Info = nullptr;
		if (!ResolveInfo(Engine, Token, Info))
		{
			return false;
		}
		TSet<int32> Seen;
		FAngelscriptTypeUsage ReflectionUsage = FAngelscriptTypeUsage::FromTypeId(Token.TypeId);
		if (ReflectionUsage.Type.IsValid())
		{
			if (UClass* TargetClass = ReflectionUsage.GetClass())
			{
				for (TObjectIterator<UClass> It; It; ++It)
				{
					UClass* CandidateClass = *It;
					if (CandidateClass != nullptr
						&& CandidateClass != TargetClass
						&& CandidateClass->IsChildOf(TargetClass))
					{
						AddReflectionToken(Engine, CandidateClass, Seen, OutTypes);
					}
				}
			}
			else if (UScriptStruct* TargetStruct = Cast<UScriptStruct>(ReflectionUsage.GetUnrealStruct()))
			{
				for (TObjectIterator<UScriptStruct> It; It; ++It)
				{
					UScriptStruct* CandidateStruct = *It;
					if (CandidateStruct != nullptr
						&& CandidateStruct != TargetStruct
						&& CandidateStruct->IsChildOf(TargetStruct))
					{
						AddReflectionToken(Engine, CandidateStruct, Seen, OutTypes);
					}
				}
			}
		}
		for (asUINT Index = 0; Index < Engine->GetObjectTypeCount(); ++Index)
		{
			asITypeInfo* Candidate = Engine->GetObjectTypeByIndex(Index);
			if (Candidate != nullptr && Candidate != Info && Candidate->DerivesFrom(Info))
			{
				AddTypeInfoToken(Engine, Candidate, Seen, OutTypes);
			}
		}
		for (asUINT ModuleIndex = 0; ModuleIndex < Engine->GetModuleCount(); ++ModuleIndex)
		{
			asIScriptModule* Module = Engine->GetModuleByIndex(ModuleIndex);
			if (Module == nullptr)
			{
				continue;
			}
			for (asUINT TypeIndex = 0; TypeIndex < Module->GetObjectTypeCount(); ++TypeIndex)
			{
				asITypeInfo* Candidate = Module->GetObjectTypeByIndex(TypeIndex);
				if (Candidate != nullptr && Candidate->DerivesFrom(Info))
				{
					AddTypeInfoToken(Engine, Candidate, Seen, OutTypes);
				}
			}
		}
		SortTokens(Engine, OutTypes);
		return true;
	}

	bool QueryProperty(
		const FRuntimeEpochToken& ExpectedEpoch,
		const FProperty* Property,
		FPropertySnapshot& OutSnapshot)
	{
		OutSnapshot = FPropertySnapshot();
		OutSnapshot.Epoch = ExpectedEpoch;
		if (!IsInGameThread())
		{
			OutSnapshot.Status = EFoundationQueryStatus::Unsupported;
			return false;
		}
		if (!ExpectedEpoch.IsValid())
		{
			OutSnapshot.Status = EFoundationQueryStatus::Invalid;
			return false;
		}
		if (ExpectedEpoch.Epoch != GCurrentEpoch)
		{
			OutSnapshot.Status = EFoundationQueryStatus::StaleEpoch;
			return false;
		}
		if (Property == nullptr)
		{
			OutSnapshot.Status = EFoundationQueryStatus::Invalid;
			return false;
		}
		asIScriptEngine* Engine = GetReadyEngine();
		if (Engine == nullptr || !HasReadyEpoch())
		{
			OutSnapshot.Status = IsInGameThread()
				? EFoundationQueryStatus::RuntimeNotReady
				: EFoundationQueryStatus::Unsupported;
			return false;
		}
		FProperty* BorrowedProperty = const_cast<FProperty*>(Property);
		FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromProperty(BorrowedProperty);
		OutSnapshot.Name = Property->GetName();
		OutSnapshot.Declaration = Property->GetCPPType();
		OutSnapshot.Offset = Property->GetOffset_ForInternal();
		OutSnapshot.ValueSize = Property->GetSize();
		OutSnapshot.bIsReference = Property->HasAnyPropertyFlags(CPF_ReferenceParm | CPF_OutParm);
		OutSnapshot.bIsPrivate = Property->HasAnyPropertyFlags(CPF_NativeAccessSpecifierPrivate);
		OutSnapshot.bIsProtected = Property->HasAnyPropertyFlags(CPF_NativeAccessSpecifierProtected);
		if (!Usage.Type.IsValid())
		{
			OutSnapshot.Status = EFoundationQueryStatus::NoAngelscriptType;
			return false;
		}
		OutSnapshot.ScriptDeclaration = Usage.GetAngelscriptDeclaration();
		OutSnapshot.bIsPOD = !Usage.NeedCopy();
		OutSnapshot.bCanCreateProperty = Usage.CanCreateProperty();
		OutSnapshot.TypeId = ResolveTypeIdByDeclaration(Engine, OutSnapshot.ScriptDeclaration);
		if (OutSnapshot.TypeId >= 0)
		{
			const FString Canonical = TypeDeclaration(Engine, OutSnapshot.TypeId);
			if (Canonical.IsEmpty()
				|| ResolveTypeIdByDeclaration(Engine, Canonical) != OutSnapshot.TypeId)
			{
				OutSnapshot.TypeId = asINVALID_TYPE;
				OutSnapshot.TypeToken = FTypeToken();
				OutSnapshot.Status = EFoundationQueryStatus::Unknown;
				return false;
			}
			OutSnapshot.TypeToken = FTypeToken{OutSnapshot.TypeId, EpochLow(GCurrentEpoch)};
		}
		asITypeInfo* ScriptType = Usage.Type->GetAngelscriptTypeInfo(Usage);
		if (ScriptType == nullptr && !Usage.IsPrimitive())
		{
			OutSnapshot.Status = EFoundationQueryStatus::NoTypeInfo;
			return false;
		}
		if (OutSnapshot.TypeId < 0)
		{
			OutSnapshot.Status = EFoundationQueryStatus::Unknown;
			return false;
		}
		OutSnapshot.Status = EFoundationQueryStatus::Ready;
		return true;
	}

	FString GetPrimitiveTypeDeclaration(EPrimitiveType Type)
	{
		asIScriptEngine* Engine = GetReadyEngine();
		if (Engine == nullptr || !HasReadyEpoch())
		{
			return FString();
		}
		int32 TypeId = -1;
		switch (Type)
		{
		case EPrimitiveType::Void: TypeId = asTYPEID_VOID; break;
		case EPrimitiveType::Bool: TypeId = asTYPEID_BOOL; break;
		case EPrimitiveType::Int8: TypeId = asTYPEID_INT8; break;
		case EPrimitiveType::Int16: TypeId = asTYPEID_INT16; break;
		case EPrimitiveType::Int32: TypeId = asTYPEID_INT32; break;
		case EPrimitiveType::Int64: TypeId = asTYPEID_INT64; break;
		case EPrimitiveType::UInt8: TypeId = asTYPEID_UINT8; break;
		case EPrimitiveType::UInt16: TypeId = asTYPEID_UINT16; break;
		case EPrimitiveType::UInt32: TypeId = asTYPEID_UINT32; break;
		case EPrimitiveType::UInt64: TypeId = asTYPEID_UINT64; break;
		case EPrimitiveType::Float: TypeId = asTYPEID_FLOAT32; break;
		case EPrimitiveType::Double: TypeId = asTYPEID_FLOAT64; break;
		default: return FString();
		}
		const FString Declaration = TypeDeclaration(Engine, TypeId);
		return ResolveTypeIdByDeclaration(Engine, Declaration) == TypeId ? Declaration : FString();
	}

	bool FormatSignature(const FString& Format, const TArray<FString>& TypeNames, FString& OutSignature)
	{
		OutSignature.Reset();
		int32 SequentialIndex = 0;
		for (int32 Index = 0; Index < Format.Len(); ++Index)
		{
			const TCHAR Character = Format[Index];
			if (Character == TEXT('}'))
			{
				OutSignature.Reset();
				return false;
			}
			if (Character != TEXT('{'))
			{
				OutSignature.AppendChar(Character);
				continue;
			}

			++Index;
			if (Index >= Format.Len())
			{
				OutSignature.Reset();
				return false;
			}
			int32 ReplacementIndex = INDEX_NONE;
			if (Format[Index] == TEXT('}'))
			{
				ReplacementIndex = SequentialIndex++;
				if (ReplacementIndex >= TypeNames.Num())
				{
					OutSignature.Reset();
					return false;
				}
				OutSignature += TypeNames[ReplacementIndex];
				continue;
			}

			if (!FChar::IsDigit(Format[Index]))
			{
				OutSignature.Reset();
				return false;
			}
			int64 ParsedIndex = 0;
			while (Index < Format.Len() && FChar::IsDigit(Format[Index]))
			{
				ParsedIndex = ParsedIndex * 10 + (Format[Index] - TEXT('0'));
				if (ParsedIndex > std::numeric_limits<int32>::max())
				{
					OutSignature.Reset();
					return false;
				}
				++Index;
			}
			if (Index >= Format.Len() || Format[Index] != TEXT('}') || ParsedIndex >= TypeNames.Num())
			{
				OutSignature.Reset();
				return false;
			}
			OutSignature += TypeNames[static_cast<int32>(ParsedIndex)];
		}
		return true;
	}
}
