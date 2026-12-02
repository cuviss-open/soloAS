// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationAny.h"
#include "AngelscriptManualBindCoreFoundationAnyPrivate.h"
#include "AngelscriptManualBindCoreFoundationAnyObjectPrivate.h"

#include "AngelscriptInclude.h"
#include "AngelscriptManager.h"
#include "ClassGenerator/ASStruct.h"
#include "UObject/Class.h"

namespace AngelscriptAutoBind::Foundation
{
	namespace
	{
		bool IsAnyAligned(const void* Address, int32 Alignment)
		{
			return Address != nullptr && Alignment > 0
				&& (reinterpret_cast<UPTRINT>(Address) % static_cast<UPTRINT>(Alignment)) == 0;
		}

		bool IsNonUObject(const FTypeToken& Token)
		{
			UClass* Class = nullptr;
			return !TryGetUClass(Token, Class) || Class == nullptr;
		}

		/** Value-header currency: an inline epoch compare; stale headers are inert. */
		bool IsHeaderCurrent(int32 TypeId, uint32 Epoch)
		{
			return TypeId >= 0 && Epoch != 0 && Epoch == GetRuntimeEpochLow();
		}

		/** Resolves a canonical declaration to its current TypeId via the Runtime type cache. */
		int32 ResolveDeclarationTypeId(const TCHAR* Declaration)
		{
			if (Declaration == nullptr)
			{
				return -1;
			}
			FTypeSnapshot Snapshot;
			ResolveTypeByDeclaration(Declaration, Snapshot);
			return Snapshot.Token.IsValid() ? Snapshot.Token.TypeId : -1;
		}

		bool IsAnyScriptStructType(const FAngelscriptTypeUsage& Usage)
		{
			return Cast<UASStruct>(Usage.GetUnrealStruct()) != nullptr;
		}

	}

	bool ResolveAnyTypeToken(int32 TypeId, FTypeToken& OutToken)
	{
		OutToken = FTypeToken();
		if (!IsInGameThread() || TypeId < 0 || GetRuntimeEpochLow() == 0)
		{
			return false;
		}
		const FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(TypeId);
		if (UASStruct* Struct = Cast<UASStruct>(Usage.GetUnrealStruct()))
		{
			// Script structs belong to their module and need not resolve through
			// the engine's global declaration table. Validate the actual type identity.
			asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
			asITypeInfo* Info = Engine->GetTypeInfoById(TypeId);
			if (Info == nullptr || Struct->ScriptType != Info)
			{
				return false;
			}
			OutToken = FTypeToken{TypeId, GetRuntimeEpochLow()};
			return true;
		}
		FTypeSnapshot Snapshot;
		if (!ResolveTypeById(TypeId, Snapshot))
		{
			return false;
		}
		OutToken = Snapshot.Token;
		return OutToken.IsValid();
	}

	void SetAnyFailureReason(FString* OutReason, const TCHAR* Reason)
	{
		if (OutReason != nullptr)
		{
			*OutReason = Reason == nullptr ? AnyReason::InvalidValue : Reason;
		}
	}

	bool ResolveAnyOperations(
		const FTypeToken& Token,
		bool bRequireCopy,
		FTypeOperationsSnapshot& OutSnapshot,
		FString& OutReason)
	{
		OutSnapshot = FTypeOperationsSnapshot();
		OutReason.Reset();
		if (!IsInGameThread())
		{
			SetAnyFailureReason(&OutReason, AnyReason::OffThread);
			return false;
		}
		if (!Token.IsValid())
		{
			SetAnyFailureReason(&OutReason, AnyReason::UnknownType);
			return false;
		}
		if (Token.Epoch != GetRuntimeEpochLow())
		{
			SetAnyFailureReason(&OutReason, AnyReason::StaleEpoch);
			return false;
		}
		const FAngelscriptTypeUsage TypeUsage = FAngelscriptTypeUsage::FromTypeId(Token.TypeId);
		const bool bIsScriptStruct = IsAnyScriptStructType(TypeUsage);
		if (bIsScriptStruct)
		{
			FTypeToken CurrentToken;
			if (!ResolveAnyTypeToken(Token.TypeId, CurrentToken) || CurrentToken != Token)
			{
				SetAnyFailureReason(&OutReason, AnyReason::UnsupportedShape);
				return false;
			}
			const int32 ValueSize = TypeUsage.GetValueSize();
			const int32 ValueAlignment = TypeUsage.GetValueAlignment();
			const bool bCanConstruct = TypeUsage.CanConstruct();
			const bool bCanDestruct = TypeUsage.CanDestruct();
			const bool bCanCopy = TypeUsage.CanCopy();
			if (ValueSize <= 0 || ValueAlignment <= 0 || !bCanConstruct || !bCanDestruct)
			{
				SetAnyFailureReason(&OutReason, AnyReason::LifecycleUnavailable);
				return false;
			}
			if (bRequireCopy && !bCanCopy)
			{
				SetAnyFailureReason(&OutReason, AnyReason::CopyUnavailable);
				return false;
			}
			OutSnapshot.Status = EFoundationQueryStatus::Ready;
			OutSnapshot.Token = Token;
			OutSnapshot.Epoch = Token.Epoch;
			OutSnapshot.ValueSize = ValueSize;
			OutSnapshot.ValueAlignment = ValueAlignment;
			OutSnapshot.bCanConstruct = bCanConstruct;
			OutSnapshot.bNeedConstruct = TypeUsage.NeedConstruct();
			OutSnapshot.bCanCopy = bCanCopy;
			OutSnapshot.bNeedCopy = TypeUsage.NeedCopy();
			OutSnapshot.bCanDestruct = bCanDestruct;
			OutSnapshot.bNeedDestruct = TypeUsage.NeedDestruct();
			return true;
		}
		FTypeSnapshot TypeSnapshot;
		if (!ResolveTypeByToken(Token, TypeSnapshot))
		{
			SetAnyFailureReason(&OutReason, AnyReason::UnsupportedShape);
			return false;
		}
		if (!IsNonUObject(Token))
		{
			SetAnyFailureReason(&OutReason, AnyReason::UObjectRejected);
			return false;
		}
		FTypeOperationHandle Operations;
		if (!AcquireTypeOperations(Token, Operations, OutSnapshot)
			|| !IsTypeOperationForToken(Operations, Token)
			|| !OutSnapshot.IsLifecycleComplete())
		{
			SetAnyFailureReason(&OutReason, AnyReason::LifecycleUnavailable);
			return false;
		}
		if (const FTypeOperationState* Captured = GetTypeOperationState(Operations))
		{
			if (Captured->Usage.GetUnrealStruct() != nullptr)
			{
				SetAnyFailureReason(&OutReason, AnyReason::UnsupportedShape);
				return false;
			}
		}
		if (bRequireCopy && !OutSnapshot.IsCopyComplete())
		{
			SetAnyFailureReason(&OutReason, AnyReason::CopyUnavailable);
			return false;
		}
		return true;
	}

	bool IsAnyInlineBufferShape(const FTypeOperationsSnapshot& Snapshot)
	{
		const FAngelscriptTypeUsage TypeUsage = FAngelscriptTypeUsage::FromTypeId(Snapshot.Token.TypeId);
		if (IsAnyScriptStructType(TypeUsage))
		{
			return false;
		}
		const int32 Alignment = Snapshot.ValueAlignment;
		return Snapshot.IsCopyComplete()
			&& Snapshot.ValueSize > 0
			&& Snapshot.ValueSize <= FAnyBuffer::InlineCapacity
			&& Alignment > 0
			&& Alignment <= alignof(FAnyBuffer)
			&& (Alignment & (Alignment - 1)) == 0
			&& !Snapshot.bNeedConstruct
			&& !Snapshot.bNeedDestruct;
	}

	bool ResolveAnyOperationsByDeclaration(
		const TCHAR* Declaration,
		bool bRequireCopy,
		FTypeToken& OutToken,
		FTypeOperationsSnapshot& OutSnapshot,
		FString& OutReason)
	{
		OutToken = FTypeToken();
		FTypeSnapshot Type;
		if (Declaration == nullptr || !ResolveTypeByDeclaration(Declaration, Type)
			|| !Type.Token.IsValid())
		{
			SetAnyFailureReason(&OutReason, AnyReason::UnknownType);
			return false;
		}
		if (!ResolveAnyOperations(Type.Token, bRequireCopy, OutSnapshot, OutReason))
		{
			return false;
		}
		OutToken = Type.Token;
		return true;
	}

	UScriptStruct* ResolveAnyScriptStruct(const FTypeToken& Token)
	{
		const FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(Token.TypeId);
		if (!IsAnyScriptStructType(Usage))
		{
			return nullptr;
		}
		return Cast<UScriptStruct>(Usage.GetUnrealStruct());
	}

	bool CreateAnyValueOwner(
		const FTypeToken& Token,
		const void* Source,
		TSharedPtr<void, ESPMode::ThreadSafe>& OutOwner)
	{
		OutOwner.Reset();
		FTypeOperationsSnapshot Snapshot;
		FString Reason;
		if (!ResolveAnyOperations(Token, Source != nullptr, Snapshot, Reason))
		{
			return false;
		}
		const FAngelscriptTypeUsage TypeUsage = FAngelscriptTypeUsage::FromTypeId(Token.TypeId);
		if (!IsAnyScriptStructType(TypeUsage))
		{
			OutOwner = Source == nullptr
				? MakeSharedValueDefault(Token.TypeId, Token.Epoch)
				: MakeSharedValueCopy(Token.TypeId, Token.Epoch, Source);
			return OutOwner.IsValid();
		}

		UScriptStruct* ScriptStruct = ResolveAnyScriptStruct(Token);
		if (ScriptStruct == nullptr)
		{
			return false;
		}
		void* Address = FMemory::Malloc(Snapshot.ValueSize, Snapshot.ValueAlignment);
		if (Address == nullptr || !IsAnyAligned(Address, Snapshot.ValueAlignment))
		{
			FMemory::Free(Address);
			return false;
		}
		FMemory::Memzero(Address, Snapshot.ValueSize);
		ScriptStruct->InitializeStruct(Address, 1);
		if (Source != nullptr)
		{
			// The wildcard binding supplies a value typed by this script struct.
			ScriptStruct->CopyScriptStruct(Address, const_cast<void*>(Source), 1);
		}
		const auto Entry = GetAnyObjectRuntime().AddBoxedScriptStructOwner(Address, ScriptStruct);
		OutOwner = MakeShareable(Address,
			[Entry](void* Value)
			{
				if (Entry->Address != nullptr)
					Entry->Struct->DestroyStruct(Value);
				FMemory::Free(Value);
			});
		return OutOwner.IsValid();
	}

	void ReleaseAnyBoxedScriptStructOwner(
		const void* Address,
		TSharedPtr<void, ESPMode::ThreadSafe>& Owner)
	{
		GetAnyObjectRuntime().ReleaseBoxedScriptStructOwner(Address, Owner);
	}
}

// The value wrappers are global USTRUCTs.  Keep their member definitions in
// the global namespace while importing only the Foundation implementation
// symbols they need for this translation unit.
namespace
{
	using AngelscriptAutoBind::Foundation::FAnyStrongObjectSlot;
	using AngelscriptAutoBind::Foundation::FAnyWeakObjectSlot;
	using AngelscriptAutoBind::Foundation::FTypeOperationState;
	using AngelscriptAutoBind::Foundation::FTypeOperationsSnapshot;
	using AngelscriptAutoBind::Foundation::FTypeSnapshot;
	using AngelscriptAutoBind::Foundation::FTypeToken;
	using AngelscriptAutoBind::Foundation::GetAnyObjectRuntime;
	using AngelscriptAutoBind::Foundation::GetRuntimeEpochLow;
	using AngelscriptAutoBind::Foundation::IsAnyInlineBufferShape;
	using AngelscriptAutoBind::Foundation::IsAnyAligned;
	using AngelscriptAutoBind::Foundation::IsHeaderCurrent;
	using AngelscriptAutoBind::Foundation::MakeSharedValueCopy;
	using AngelscriptAutoBind::Foundation::MakeSharedValueDefault;
	using AngelscriptAutoBind::Foundation::ResolveDeclarationTypeId;
	using AngelscriptAutoBind::Foundation::ResolveTypeByUStruct;
	using AngelscriptAutoBind::Foundation::ResolveTypeOperations;
	using AngelscriptAutoBind::Foundation::ResolveAnyOperations;
	using AngelscriptAutoBind::Foundation::ResolveAnyOperationsByDeclaration;
	using AngelscriptAutoBind::Foundation::ReleaseAnyBoxedScriptStructOwner;
	using AngelscriptAutoBind::Foundation::IsAnyScriptStructType;
	using AngelscriptAutoBind::Foundation::ValidateAnyObjectAdmission;
}

	FAnyBuffer FAnyBuffer::MakeDefault(const FTypeToken& Token)
	{
		FAnyBuffer Result;
		FTypeOperationsSnapshot Snapshot;
		FString Reason;
		if (ResolveAnyOperations(Token, true, Snapshot, Reason)
			&& IsAnyInlineBufferShape(Snapshot)
			&& IsAnyAligned(Result.InlineStorage, Snapshot.ValueAlignment))
		{
			FMemory::Memzero(Result.InlineStorage, sizeof(Result.InlineStorage));
			Result.TypeId = Token.TypeId;
			Result.Epoch = Token.Epoch;
		}
		return Result;
	}

	FAnyBuffer FAnyBuffer::MakeCopy(const FTypeToken& Token, const void* Source)
	{
		FAnyBuffer Result;
		if (Source == nullptr)
		{
			return Result;
		}
		FTypeOperationsSnapshot Snapshot;
		FString Reason;
		if (!ResolveAnyOperations(Token, true, Snapshot, Reason)
			|| !IsAnyInlineBufferShape(Snapshot)
			|| !IsAnyAligned(Source, Snapshot.ValueAlignment))
		{
			return Result;
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(Token.TypeId, Token.Epoch);
		if (Ops == nullptr)
		{
			return Result;
		}
		FMemory::Memzero(Result.InlineStorage, sizeof(Result.InlineStorage));
		if (!Ops->CopyValue(Source, Result.InlineStorage))
		{
			return Result;
		}
		Result.TypeId = Token.TypeId;
		Result.Epoch = Token.Epoch;
		return Result;
	}

	FAnyBuffer::FAnyBuffer(const FAnyBuffer& Other)
	{
		if (!Other.IsCurrent())
		{
			return;
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(Other.TypeId, Other.Epoch);
		if (Ops == nullptr)
		{
			return;
		}
		FMemory::Memzero(InlineStorage, sizeof(InlineStorage));
		if (!Ops->CopyValue(Other.InlineStorage, InlineStorage))
		{
			return;
		}
		TypeId = Other.TypeId;
		Epoch = Other.Epoch;
	}

	FAnyBuffer::FAnyBuffer(FAnyBuffer&& Other) noexcept
	{
		FMemory::Memcpy(InlineStorage, Other.InlineStorage, sizeof(InlineStorage));
		TypeId = Other.TypeId;
		Epoch = Other.Epoch;
		Other.TypeId = -1;
		Other.Epoch = 0;
	}

	FAnyBuffer& FAnyBuffer::operator=(const FAnyBuffer& Other)
	{
		Assign(Other);
		return *this;
	}

	FAnyBuffer& FAnyBuffer::operator=(FAnyBuffer&& Other) noexcept
	{
		if (this != &Other)
		{
			FMemory::Memcpy(InlineStorage, Other.InlineStorage, sizeof(InlineStorage));
			TypeId = Other.TypeId;
			Epoch = Other.Epoch;
			Other.TypeId = -1;
			Other.Epoch = 0;
		}
		return *this;
	}

	FAnyBuffer::~FAnyBuffer() = default;

	bool FAnyBuffer::IsValid() const
	{
		return IsCurrent();
	}

	bool FAnyBuffer::IsCurrent() const
	{
		return IsHeaderCurrent(TypeId, Epoch);
	}

	bool FAnyBuffer::IsType(const FTypeToken& Token) const
	{
		return TypeId >= 0 && Token.TypeId == TypeId && Token.Epoch == Epoch;
	}

	FTypeToken FAnyBuffer::GetTypeToken() const
	{
		return TypeId >= 0 ? FTypeToken{TypeId, Epoch} : FTypeToken();
	}

	bool FAnyBuffer::Assign(const FAnyBuffer& Other)
	{
		if (this == &Other)
		{
			return true;
		}
		if (Other.TypeId < 0)
		{
			TypeId = -1;
			Epoch = 0;
			return true;
		}
		if (!Other.IsCurrent())
		{
			return false;
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(Other.TypeId, Other.Epoch);
		if (Ops == nullptr)
		{
			return false;
		}
		FMemory::Memzero(InlineStorage, sizeof(InlineStorage));
		if (!Ops->CopyValue(Other.InlineStorage, InlineStorage))
		{
			return false;
		}
		TypeId = Other.TypeId;
		Epoch = Other.Epoch;
		return true;
	}

	void FAnyBuffer::Reset()
	{
		TypeId = -1;
		Epoch = 0;
		FMemory::Memzero(InlineStorage, sizeof(InlineStorage));
	}

	bool FAnyBuffer::SetInt(int32 Value)
	{
		FTypeToken Token;
		FTypeOperationsSnapshot Snapshot;
		FString Reason;
		if (!ResolveAnyOperationsByDeclaration(TEXT("int"), true, Token, Snapshot, Reason))
		{
			return false;
		}
		return SetValue(Token, &Value);
	}

	bool FAnyBuffer::GetInt(int32& OutValue) const
	{
		if (!IsValid() || TypeId != ResolveDeclarationTypeId(TEXT("int")))
		{
			return false;
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(TypeId, Epoch);
		if (Ops == nullptr || Ops->ValueSize != static_cast<int32>(sizeof(int32)))
		{
			return false;
		}
		FMemory::Memcpy(&OutValue, InlineStorage, sizeof(int32));
		return true;
	}

	bool FAnyBuffer::SetValue(const FTypeToken& Token, const void* Source)
	{
		if (!IsInGameThread() || Source == nullptr || !Token.IsValid())
		{
			return false;
		}
		if (TypeId >= 0)
		{
			// A stale header is inert; a live header only accepts its exact type.
			if (!IsCurrent() || Token.TypeId != TypeId || Token.Epoch != Epoch)
			{
				return false;
			}
			const FTypeOperationState* Ops = ResolveTypeOperations(TypeId, Epoch);
			return Ops != nullptr && Ops->CopyValue(Source, InlineStorage);
		}
		FTypeOperationsSnapshot Snapshot;
		FString Reason;
		if (!ResolveAnyOperations(Token, true, Snapshot, Reason)
			|| !IsAnyInlineBufferShape(Snapshot)
			|| !IsAnyAligned(Source, Snapshot.ValueAlignment))
		{
			return false;
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(Token.TypeId, Token.Epoch);
		if (Ops == nullptr)
		{
			return false;
		}
		FMemory::Memzero(InlineStorage, sizeof(InlineStorage));
		if (!Ops->CopyValue(Source, InlineStorage))
		{
			return false;
		}
		TypeId = Token.TypeId;
		Epoch = Token.Epoch;
		return true;
	}

	bool FAnyBuffer::GetValue(const FTypeToken& Token, void* Destination) const
	{
		if (!IsInGameThread() || Destination == nullptr || !IsCurrent()
			|| Token.TypeId != TypeId || Token.Epoch != Epoch)
		{
			return false;
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(TypeId, Epoch);
		return Ops != nullptr && IsAnyAligned(Destination, Ops->ValueAlignment)
			&& Ops->CopyValue(InlineStorage, Destination);
	}

	bool FAnyBuffer::EqualsByValue(const FAnyBuffer& Other) const
	{
		if (!IsValid() || !Other.IsValid() || TypeId != Other.TypeId)
		{
			return false;
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(TypeId, Epoch);
		return Ops != nullptr
			&& FMemory::Memcmp(InlineStorage, Other.InlineStorage, Ops->ValueSize) == 0;
	}

#if WITH_DEV_AUTOMATION_TESTS
	void FAnyBuffer::InvalidateForTest()
	{
		Epoch = 0;
	}
#endif

FAny::FAny(const FAny& Other)
{
	Assign(Other);
}

FAny::FAny(FAny&& Other) noexcept
	: Value(MoveTemp(Other.Value))
{
	// TVariant move leaves the source index unchanged; return the source to None
	// so its destructor neither accounts nor releases the moved object slot.
	Other.Value.Emplace<FEmptyVariantState>();
}

FAny& FAny::operator=(const FAny& Other)
{
	Assign(Other);
	return *this;
}

FAny& FAny::operator=(FAny&& Other) noexcept
{
	if (this != &Other)
	{
		ReleaseObjectStorage();
		Value = MoveTemp(Other.Value);
		Other.Value.Emplace<FEmptyVariantState>();
	}
	return *this;
}

FAny::~FAny()
{
	ReleaseObjectStorage();
}

const FAnyWeakObjectSlot* FAny::GetWeakSlot() const
{
	return Value.TryGet<FAnyWeakObjectSlot>();
}

const FAnyStrongObjectSlot* FAny::GetStrongSlot() const
{
	return Value.TryGet<FAnyStrongObjectSlot>();
}

bool FAny::IsObjectModeCurrent() const
{
	uint32 CapturedEpoch = 0;
	if (const FAnyWeakObjectSlot* WeakSlot = GetWeakSlot())
	{
		CapturedEpoch = WeakSlot->Epoch;
	}
	else if (const FAnyStrongObjectSlot* StrongSlot = GetStrongSlot())
	{
		CapturedEpoch = StrongSlot->Epoch;
	}
	else
	{
		return false;
	}
	return CapturedEpoch != 0 && CapturedEpoch == GetRuntimeEpochLow()
		&& GetAnyObjectRuntime().CanCreate();
}

UObject* FAny::ResolveObject() const
{
	if (!IsInGameThread())
	{
		return nullptr;
	}
	UClass* DeclaredClass = nullptr;
	UObject* Object = nullptr;
	if (const FAnyWeakObjectSlot* WeakSlot = GetWeakSlot())
	{
		DeclaredClass = WeakSlot->DeclaredClass;
		Object = WeakSlot->Object.Get();
	}
	else if (const FAnyStrongObjectSlot* StrongSlot = GetStrongSlot())
	{
		DeclaredClass = StrongSlot->DeclaredClass;
		Object = StrongSlot->Object.Get();
	}
	else
	{
		return nullptr;
	}
	if (DeclaredClass == nullptr || !DeclaredClass->IsValidLowLevelFast() || Object == nullptr)
	{
		return nullptr;
	}
	return Object->IsA(DeclaredClass) ? Object : nullptr;
}

void FAny::ReleaseObjectStorage()
{
	if (FAnyStrongObjectSlot* StrongSlot = Value.TryGet<FAnyStrongObjectSlot>())
	{
		if (StrongSlot->Object.IsValid())
		{
			// Move the owner out before the variant alternative is destroyed so the
			// strong reference always travels through the object runtime.
			TStrongObjectPtr<UObject> Owned = MoveTemp(StrongSlot->Object);
			if (IsInGameThread())
			{
				GetAnyObjectRuntime().ReleaseStrongOnGameThread(MoveTemp(Owned));
			}
			else
			{
				GetAnyObjectRuntime().EnqueueStrongRelease(MoveTemp(Owned));
			}
		}
	}
	if (Value.IsType<FAnyWeakObjectSlot>() || Value.IsType<FAnyStrongObjectSlot>())
	{
		GetAnyObjectRuntime().OnStateDestroyed();
		Value.Emplace<FEmptyVariantState>();
	}
}

EFAnyMode FAny::GetMode() const
{
	// The variant alternative order matches EFAnyMode exactly.
	return static_cast<EFAnyMode>(Value.GetIndex());
}

bool FAny::IsValid() const
{
	switch (GetMode())
	{
	case EFAnyMode::Buffer:
		return Value.Get<FAnyBuffer>().IsValid();
	case EFAnyMode::SharedPtr:
		return Value.Get<FSharedPtrAny>().IsValid();
	case EFAnyMode::WeakObject:
	case EFAnyMode::StrongObject:
		return IsObjectModeCurrent() && ResolveObject() != nullptr;
	default:
		return false;
	}
}

bool FAny::IsCurrent() const
{
	switch (GetMode())
	{
	case EFAnyMode::Buffer:
		return Value.Get<FAnyBuffer>().IsCurrent();
	case EFAnyMode::SharedPtr:
		return Value.Get<FSharedPtrAny>().IsCurrent();
	case EFAnyMode::WeakObject:
	case EFAnyMode::StrongObject:
		return IsObjectModeCurrent();
	default:
		return true;
	}
}

bool FAny::IsTypedNull() const
{
	switch (GetMode())
	{
	case EFAnyMode::Buffer:
		return Value.Get<FAnyBuffer>().GetTypeToken().IsValid()
			&& Value.Get<FAnyBuffer>().IsCurrent() && !Value.Get<FAnyBuffer>().IsValid();
	case EFAnyMode::SharedPtr:
		return Value.Get<FSharedPtrAny>().GetTypeToken().IsValid()
			&& Value.Get<FSharedPtrAny>().IsCurrent() && !Value.Get<FSharedPtrAny>().IsValid();
	case EFAnyMode::WeakObject:
	case EFAnyMode::StrongObject:
	{
		uint32 bHasObject = 0;
		if (const FAnyWeakObjectSlot* WeakSlot = GetWeakSlot())
		{
			bHasObject = WeakSlot->bHasObject;
		}
		else if (const FAnyStrongObjectSlot* StrongSlot = GetStrongSlot())
		{
			bHasObject = StrongSlot->bHasObject;
		}
		return IsObjectModeCurrent() && bHasObject == 0;
	}
	default:
		return false;
	}
}

FTypeToken FAny::GetTypeToken() const
{
	switch (GetMode())
	{
	case EFAnyMode::Buffer:
		return Value.Get<FAnyBuffer>().GetTypeToken();
	case EFAnyMode::SharedPtr:
		return Value.Get<FSharedPtrAny>().GetTypeToken();
	case EFAnyMode::WeakObject:
	case EFAnyMode::StrongObject:
	{
		UClass* DeclaredClass = nullptr;
		if (const FAnyWeakObjectSlot* WeakSlot = GetWeakSlot())
		{
			DeclaredClass = WeakSlot->DeclaredClass;
		}
		else if (const FAnyStrongObjectSlot* StrongSlot = GetStrongSlot())
		{
			DeclaredClass = StrongSlot->DeclaredClass;
		}
		// The object modes keep no token; deriving it from the declared class is a
		// cold path guarded against stale class pointers.
		if (DeclaredClass != nullptr && DeclaredClass->IsValidLowLevelFast())
		{
			FTypeSnapshot Snapshot;
			if (ResolveTypeByUStruct(DeclaredClass, Snapshot))
			{
				return Snapshot.Token;
			}
		}
		return FTypeToken();
	}
	default:
		return FTypeToken();
	}
}

bool FAny::Assign(const FAny& Other)
{
	if (this == &Other)
	{
		return true;
	}
	if (!Other.IsCurrent())
	{
		return false;
	}
	FAny NewValue;
	switch (Other.GetMode())
	{
	case EFAnyMode::Buffer:
		NewValue.Value.Emplace<FAnyBuffer>(Other.Value.Get<FAnyBuffer>());
		if (Other.Value.Get<FAnyBuffer>().GetTypeToken().IsValid()
			&& NewValue.Value.Get<FAnyBuffer>().GetTypeToken()
				!= Other.Value.Get<FAnyBuffer>().GetTypeToken())
		{
			return false;
		}
		break;
	case EFAnyMode::SharedPtr:
		NewValue.Value.Emplace<FSharedPtrAny>(Other.Value.Get<FSharedPtrAny>());
		if (Other.Value.Get<FSharedPtrAny>().GetTypeToken().IsValid()
			&& NewValue.Value.Get<FSharedPtrAny>().GetTypeToken()
				!= Other.Value.Get<FSharedPtrAny>().GetTypeToken())
		{
			return false;
		}
		break;
	case EFAnyMode::WeakObject:
	case EFAnyMode::StrongObject:
	{
		const FAnyWeakObjectSlot* OtherWeak = Other.GetWeakSlot();
		const FAnyStrongObjectSlot* OtherStrong = Other.GetStrongSlot();
		UClass* DeclaredClass = nullptr;
		UObject* Object = nullptr;
		if (OtherWeak != nullptr)
		{
			DeclaredClass = OtherWeak->DeclaredClass;
			Object = OtherWeak->Object.Get();
		}
		else if (OtherStrong != nullptr)
		{
			DeclaredClass = OtherStrong->DeclaredClass;
			Object = OtherStrong->Object.Get();
		}
		else
		{
			return false;
		}
		if (!ValidateAnyObjectAdmission(Other.GetTypeToken(), DeclaredClass, Object))
		{
			return false;
		}
		if (OtherStrong != nullptr)
		{
			NewValue.Value.Emplace<FAnyStrongObjectSlot>(*OtherStrong);
			if (NewValue.Value.Get<FAnyStrongObjectSlot>().Object.IsValid())
			{
				GetAnyObjectRuntime().AddStrongReference();
			}
		}
		else
		{
			NewValue.Value.Emplace<FAnyWeakObjectSlot>(*OtherWeak);
		}
		GetAnyObjectRuntime().OnStateCreated();
		break;
	}
	case EFAnyMode::None:
		break;
	}
	*this = MoveTemp(NewValue);
	return true;
}

void FAny::Reset()
{
	// Reset is the unconditional, safe detach operation.  Typed-null is only
	// created by an explicit object setter and must not survive Reset().
	if (Value.IsType<FAnyWeakObjectSlot>() || Value.IsType<FAnyStrongObjectSlot>())
	{
		ReleaseObjectStorage();
	}
	else
	{
		Value.Emplace<FEmptyVariantState>();
	}
}

bool FAny::SetValue(const FTypeToken& Token, const void* Source)
{
	if (!IsInGameThread() || Source == nullptr || !Token.IsValid())
	{
		return false;
	}
	UClass* ObjectClass = nullptr;
	if (TryGetUClass(Token, ObjectClass) && ObjectClass != nullptr)
	{
		return SetWeakObject(Token, ObjectClass, *static_cast<UObject* const*>(Source));
	}
	FTypeOperationsSnapshot Snapshot;
	FString Reason;
	if (!ResolveAnyOperations(Token, true, Snapshot, Reason))
	{
		return false;
	}
	FAny NewValue;
	if (IsAnyInlineBufferShape(Snapshot))
	{
		NewValue.Value.Emplace<FAnyBuffer>();
		if (!NewValue.Value.Get<FAnyBuffer>().SetValue(Token, Source))
		{
			return false;
		}
	}
	else
	{
		NewValue.Value.Emplace<FSharedPtrAny>();
		if (!NewValue.Value.Get<FSharedPtrAny>().SetValue(Token, Source))
		{
			return false;
		}
	}
	*this = MoveTemp(NewValue);
	return true;
}

bool FAny::GetValue(const FTypeToken& Token, void* Destination) const
{
	if (!IsInGameThread() || Destination == nullptr)
	{
		return false;
	}
	if (const FAnyBuffer* Buffer = Value.TryGet<FAnyBuffer>())
	{
		return Buffer->GetValue(Token, Destination);
	}
	if (const FSharedPtrAny* Shared = Value.TryGet<FSharedPtrAny>())
	{
		return Shared->GetValue(Token, Destination);
	}
	return false;
}

bool FAny::SetWeakObject(const FTypeToken& Token, UClass* DeclaredClass, UObject* Object)
{
	if (!ValidateAnyObjectAdmission(Token, DeclaredClass, Object))
	{
		return false;
	}
	FAny NewValue;
	NewValue.Value.Emplace<FAnyWeakObjectSlot>();
	FAnyWeakObjectSlot& Slot = NewValue.Value.Get<FAnyWeakObjectSlot>();
	Slot.Object = Object;
	Slot.DeclaredClass = DeclaredClass;
	Slot.Epoch = Token.Epoch;
	Slot.bHasObject = Object != nullptr ? 1u : 0u;
	GetAnyObjectRuntime().OnStateCreated();
	*this = MoveTemp(NewValue);
	return true;
}

bool FAny::SetStrongObject(const FTypeToken& Token, UClass* DeclaredClass, UObject* Object)
{
	if (!ValidateAnyObjectAdmission(Token, DeclaredClass, Object))
	{
		return false;
	}
	FAny NewValue;
	NewValue.Value.Emplace<FAnyStrongObjectSlot>();
	FAnyStrongObjectSlot& Slot = NewValue.Value.Get<FAnyStrongObjectSlot>();
	Slot.Object.Reset(Object);
	Slot.DeclaredClass = DeclaredClass;
	Slot.Epoch = Token.Epoch;
	Slot.bHasObject = Object != nullptr ? 1u : 0u;
	if (Object != nullptr)
	{
		GetAnyObjectRuntime().AddStrongReference();
	}
	GetAnyObjectRuntime().OnStateCreated();
	*this = MoveTemp(NewValue);
	return true;
}

bool FAny::GetObject(const FTypeToken& Token, UObject*& OutObject) const
{
	OutObject = nullptr;
	if (!IsInGameThread() || !IsObjectModeCurrent())
	{
		return false;
	}
	UClass* DeclaredClass = nullptr;
	if (const FAnyWeakObjectSlot* WeakSlot = GetWeakSlot())
	{
		DeclaredClass = WeakSlot->DeclaredClass;
	}
	else if (const FAnyStrongObjectSlot* StrongSlot = GetStrongSlot())
	{
		DeclaredClass = StrongSlot->DeclaredClass;
	}
	if (DeclaredClass == nullptr || !DeclaredClass->IsValidLowLevelFast())
	{
		return false;
	}
	UClass* RequestedClass = nullptr;
	if (!TryGetUClass(Token, RequestedClass) || RequestedClass == nullptr
		|| !DeclaredClass->IsChildOf(RequestedClass))
	{
		return false;
	}
	OutObject = ResolveObject();
	return OutObject == nullptr
		? IsTypedNull()
		: OutObject->IsA(RequestedClass);
}

bool FAny::IsObjectOfClass(const UClass* QueryClass) const
{
	if (!IsObjectModeCurrent())
	{
		return false;
	}
	UObject* Object = ResolveObject();
	return Object != nullptr && Object->IsA(QueryClass);
}

bool FAny::SetInt(int32 InValue)
{
	FTypeSnapshot Snapshot;
	return ResolveTypeByDeclaration(TEXT("int"), Snapshot)
		&& SetValue(Snapshot.Token, &InValue);
}

bool FAny::GetInt(int32& OutValue) const
{
	if (const FAnyBuffer* Buffer = Value.TryGet<FAnyBuffer>())
	{
		return Buffer->GetInt(OutValue);
	}
	if (const FSharedPtrAny* Shared = Value.TryGet<FSharedPtrAny>())
	{
		return Shared->GetInt(OutValue);
	}
	return false;
}

bool FAny::SetString(const FString& InValue)
{
	FTypeSnapshot Snapshot;
	return ResolveTypeByDeclaration(TEXT("FString"), Snapshot)
		&& SetValue(Snapshot.Token, &InValue);
}

bool FAny::GetString(FString& OutValue) const
{
	const FSharedPtrAny* Shared = Value.TryGet<FSharedPtrAny>();
	return Shared != nullptr && Shared->GetString(OutValue);
}

#if WITH_DEV_AUTOMATION_TESTS
void FAny::InvalidateForTest()
{
	if (FAnyWeakObjectSlot* WeakSlot = Value.TryGet<FAnyWeakObjectSlot>())
	{
		WeakSlot->Epoch = 0;
	}
	else if (FAnyStrongObjectSlot* StrongSlot = Value.TryGet<FAnyStrongObjectSlot>())
	{
		StrongSlot->Epoch = 0;
	}
	else if (FAnyBuffer* Buffer = Value.TryGet<FAnyBuffer>())
	{
		Buffer->InvalidateForTest();
	}
	else if (FSharedPtrAny* Shared = Value.TryGet<FSharedPtrAny>())
	{
		Shared->InvalidateForTest();
	}
}

void FAny::SetObjectRuntimeSealedForTest(bool bSealed)
{
	AngelscriptAutoBind::Foundation::GetAnyObjectRuntime().SetSealedForTest(bSealed);
}

void FAny::DrainObjectReleasesForTest()
{
	AngelscriptAutoBind::Foundation::DrainAnyObjectReleases();
}

int32 FAny::GetLiveStrongRefsForTest()
{
	return AngelscriptAutoBind::Foundation::GetAnyObjectRuntime().GetLiveStrongRefs();
}

int32 FAny::GetPendingStrongReleasesForTest()
{
	return AngelscriptAutoBind::Foundation::GetAnyObjectRuntime().GetPendingStrongReleases();
}

int32 FAny::GetLiveObjectStatesForTest()
{
	return AngelscriptAutoBind::Foundation::GetAnyObjectRuntime().GetLiveObjectStates();
}

int32 FAny::GetActiveReleaseProducersForTest()
{
	return AngelscriptAutoBind::Foundation::GetAnyObjectRuntime().GetActiveReleaseProducers();
}

int32 FAny::GetQuarantineStrongReleasesForTest()
{
	return AngelscriptAutoBind::Foundation::GetAnyObjectRuntime().GetQuarantineStrongReleases();
}

bool FAny::IsObjectRuntimeQuiescentForTest()
{
	return AngelscriptAutoBind::Foundation::IsAnyObjectRuntimeQuiescent();
}

bool FAny::CanShutdownObjectRuntimeForTest()
{
	return AngelscriptAutoBind::Foundation::CanShutdownAnyObjectRuntime();
}

void FAny::SetForcePrimaryEnqueueFailureForTest(bool bForceFailure)
{
	AngelscriptAutoBind::Foundation::GetAnyObjectRuntime().SetForcePrimaryEnqueueFailureForTest(bForceFailure);
}

void FAny::ClearObjectReleaseFailureForTest()
{
	AngelscriptAutoBind::Foundation::GetAnyObjectRuntime().ClearReleaseFailureForTest();
}

void FAny::SetReinstancingForTest(bool bInReinstancing)
{
	AngelscriptAutoBind::Foundation::GetAnyObjectRuntime().SetReinstancingForTest(bInReinstancing);
}
#endif

	FSharedPtrAny FSharedPtrAny::MakeDefault(const FTypeToken& Token)
	{
		FSharedPtrAny Result;
		if (CreateAnyValueOwner(Token, nullptr, Result.Owner))
		{
			Result.TypeId = Token.TypeId;
			Result.Epoch = Token.Epoch;
		}
		return Result;
	}

	FSharedPtrAny FSharedPtrAny::MakeCopy(const FTypeToken& Token, const void* Source)
	{
		FSharedPtrAny Result;
		if (Source == nullptr)
		{
			return Result;
		}
		if (CreateAnyValueOwner(Token, Source, Result.Owner))
		{
			Result.TypeId = Token.TypeId;
			Result.Epoch = Token.Epoch;
		}
		return Result;
	}

	FSharedPtrAny::FSharedPtrAny(const FSharedPtrAny& Other)
	{
		if (!Other.IsCurrent())
		{
			return;
		}
		Owner = Other.Owner;
		TypeId = Other.TypeId;
		Epoch = Other.Epoch;
	}

	FSharedPtrAny::FSharedPtrAny(FSharedPtrAny&& Other) noexcept
		: Owner(MoveTemp(Other.Owner)), TypeId(Other.TypeId), Epoch(Other.Epoch)
	{
		Other.TypeId = -1;
		Other.Epoch = 0;
	}

	FSharedPtrAny& FSharedPtrAny::operator=(const FSharedPtrAny& Other)
	{
		Assign(Other);
		return *this;
	}

	FSharedPtrAny& FSharedPtrAny::operator=(FSharedPtrAny&& Other) noexcept
	{
		if (this != &Other)
		{
			ReleaseAnyBoxedScriptStructOwner(Owner.Get(), Owner);
			Owner = MoveTemp(Other.Owner);
			TypeId = Other.TypeId;
			Epoch = Other.Epoch;
			Other.TypeId = -1;
			Other.Epoch = 0;
		}
		return *this;
	}

	FSharedPtrAny::~FSharedPtrAny()
	{
		Reset();
	}

	bool FSharedPtrAny::IsValid() const
	{
		return IsCurrent() && Owner.IsValid();
	}

	bool FSharedPtrAny::IsCurrent() const
	{
		return IsHeaderCurrent(TypeId, Epoch);
	}

	bool FSharedPtrAny::IsType(const FTypeToken& Token) const
	{
		return TypeId >= 0 && Token.TypeId == TypeId && Token.Epoch == Epoch;
	}

	FTypeToken FSharedPtrAny::GetTypeToken() const
	{
		return TypeId >= 0 ? FTypeToken{TypeId, Epoch} : FTypeToken();
	}

	bool FSharedPtrAny::Assign(const FSharedPtrAny& Other)
	{
		if (this == &Other)
		{
			return true;
		}
		if (Other.TypeId < 0)
		{
			ReleaseAnyBoxedScriptStructOwner(Owner.Get(), Owner);
			TypeId = -1;
			Epoch = 0;
			return true;
		}
		if (!Other.IsCurrent())
		{
			return false;
		}
		TSharedPtr<void, ESPMode::ThreadSafe> NewOwner = Other.Owner;
		ReleaseAnyBoxedScriptStructOwner(Owner.Get(), Owner);
		Owner = MoveTemp(NewOwner);
		TypeId = Other.TypeId;
		Epoch = Other.Epoch;
		return true;
	}

	void FSharedPtrAny::Reset()
	{
		ReleaseAnyBoxedScriptStructOwner(Owner.Get(), Owner);
		TypeId = -1;
		Epoch = 0;
	}

	int32 FSharedPtrAny::GetRefCount() const
	{
		return IsValid() ? Owner.GetSharedReferenceCount() : 0;
	}

	bool FSharedPtrAny::SetInt(int32 Value)
	{
		FTypeToken Token;
		FTypeOperationsSnapshot Snapshot;
		FString Reason;
		if (!ResolveAnyOperationsByDeclaration(TEXT("int"), true, Token, Snapshot, Reason))
		{
			return false;
		}
		return SetValue(Token, &Value);
	}

	bool FSharedPtrAny::GetInt(int32& OutValue) const
	{
		if (!IsValid() || TypeId != ResolveDeclarationTypeId(TEXT("int")))
		{
			return false;
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(TypeId, Epoch);
		if (Ops == nullptr || Ops->ValueSize != static_cast<int32>(sizeof(int32)))
		{
			return false;
		}
		FMemory::Memcpy(&OutValue, Owner.Get(), sizeof(int32));
		return true;
	}

	bool FSharedPtrAny::SetString(const FString& Value)
	{
		FTypeToken Token;
		FTypeOperationsSnapshot Snapshot;
		FString Reason;
		if (!ResolveAnyOperationsByDeclaration(TEXT("FString"), true, Token, Snapshot, Reason))
		{
			return false;
		}
		return SetValue(Token, &Value);
	}

	bool FSharedPtrAny::GetString(FString& OutValue) const
	{
		if (!IsValid() || TypeId != ResolveDeclarationTypeId(TEXT("FString")))
		{
			return false;
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(TypeId, Epoch);
		if (Ops == nullptr || Ops->ValueSize != static_cast<int32>(sizeof(FString)))
		{
			return false;
		}
		OutValue = *static_cast<const FString*>(Owner.Get());
		return true;
	}

	bool FSharedPtrAny::SetValue(const FTypeToken& Token, const void* Source)
	{
		if (!IsInGameThread() || Source == nullptr || !Token.IsValid())
		{
			return false;
		}
		if (TypeId >= 0)
		{
			// A stale header is inert; a live header only accepts its exact type.
			if (!IsCurrent() || Token.TypeId != TypeId || Token.Epoch != Epoch)
			{
				return false;
			}
			TSharedPtr<void, ESPMode::ThreadSafe> NewOwner;
			if (!CreateAnyValueOwner(Token, Source, NewOwner))
			{
				return false;
			}
			ReleaseAnyBoxedScriptStructOwner(Owner.Get(), Owner);
			Owner = MoveTemp(NewOwner);
			return true;
		}
		TSharedPtr<void, ESPMode::ThreadSafe> NewOwner;
		if (!CreateAnyValueOwner(Token, Source, NewOwner))
		{
			NewOwner.Reset();
			return false;
		}
		Owner = MoveTemp(NewOwner);
		TypeId = Token.TypeId;
		Epoch = Token.Epoch;
		return true;
	}

	bool FSharedPtrAny::GetValue(const FTypeToken& Token, void* Destination) const
	{
		if (!IsInGameThread() || Destination == nullptr || !IsValid()
			|| Token.TypeId != TypeId || Token.Epoch != Epoch)
		{
			return false;
		}
		const FAngelscriptTypeUsage TypeUsage = FAngelscriptTypeUsage::FromTypeId(Token.TypeId);
		if (IsAnyScriptStructType(TypeUsage))
		{
			FTypeOperationsSnapshot Snapshot;
			FString Reason;
			UScriptStruct* ScriptStruct = ResolveAnyScriptStruct(Token);
			if (ScriptStruct == nullptr || !ResolveAnyOperations(Token, true, Snapshot, Reason)
				|| !IsAnyAligned(Destination, Snapshot.ValueAlignment))
			{
				return false;
			}
			ScriptStruct->CopyScriptStruct(Destination, Owner.Get(), 1);
			return true;
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(TypeId, Epoch);
		return Ops != nullptr && Ops->IsCopyComplete()
			&& IsAnyAligned(Destination, Ops->ValueAlignment)
			&& Ops->CopyValue(Owner.Get(), Destination);
	}

	bool FSharedPtrAny::EqualsByValue(const FSharedPtrAny& Other) const
	{
		if (!IsValid() || !Other.IsValid() || TypeId != Other.TypeId)
		{
			return false;
		}
		const FTypeToken Token{TypeId, Epoch};
		const FAngelscriptTypeUsage TypeUsage = FAngelscriptTypeUsage::FromTypeId(Token.TypeId);
		if (IsAnyScriptStructType(TypeUsage))
		{
			UScriptStruct* ScriptStruct = ResolveAnyScriptStruct(Token);
			return ScriptStruct != nullptr
				&& ScriptStruct->CompareScriptStruct(Owner.Get(), Other.Owner.Get(), 0);
		}
		const FTypeOperationState* Ops = ResolveTypeOperations(TypeId, Epoch);
		if (Ops == nullptr || !Ops->IsCopyComplete())
		{
			return false;
		}
		if (TypeId == ResolveDeclarationTypeId(TEXT("int")))
		{
			return *static_cast<const int32*>(Owner.Get())
				== *static_cast<const int32*>(Other.Owner.Get());
		}
		if (TypeId == ResolveDeclarationTypeId(TEXT("FString")))
		{
			return *static_cast<const FString*>(Owner.Get())
				== *static_cast<const FString*>(Other.Owner.Get());
		}
		if (!Ops->bNeedConstruct && !Ops->bNeedDestruct)
		{
			return FMemory::Memcmp(Owner.Get(), Other.Owner.Get(), Ops->ValueSize) == 0;
		}
		return false;
	}

	bool FSharedPtrAny::EqualsByReference(const FSharedPtrAny& Other) const
	{
		return IsValid() && Other.IsValid() && TypeId == Other.TypeId
			&& Owner.Get() == Other.Owner.Get();
	}

#if WITH_DEV_AUTOMATION_TESTS
	void FSharedPtrAny::InvalidateForTest()
	{
		Epoch = 0;
	}
#endif
