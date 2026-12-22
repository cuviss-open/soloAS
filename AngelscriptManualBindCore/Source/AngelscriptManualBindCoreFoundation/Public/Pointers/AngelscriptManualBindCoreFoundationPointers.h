// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "Runtime/Launch/Resources/Version.h"
#include "AngelscriptManualBindCoreFoundationOperations.h"
#include "AngelscriptManualBindCoreFoundationPointerTags.h"
#include "HAL/CriticalSection.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

#include <atomic>
#include <type_traits>

namespace AngelscriptAutoBind::Foundation
{
	class FScriptBorrowedPointer;
	class FScriptSharedPointer;

	/**
	 * Imports a native shared owner after the caller has paired its concrete C++
	 * pointee type with Token and erased that same control block to void. The
	 * caller owns this static-type pairing responsibility; the token and erased
	 * owner do not provide general erased-pointee type safety.
	 */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ImportTrustedNativeSharedOwner(
		FScriptSharedPointer& Destination,
		const FTypeToken& Token,
		TSharedPtr<void, ESPMode::ThreadSafe>&& IncomingOwner);

	/**
	 * Process-local lease state for a borrowed native address.  It contains no
	 * Runtime or SDK pointer and never owns the pointee.
	 */
	class ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FPointerLeaseState
	{
	public:
		FPointerLeaseState() = default;
		bool IsCurrent() const;
		void Invalidate();
		bool AttachValidatedPointerTag(const FPointerTagWire& Wire);
		bool GetPointerTag(FPointerTagSnapshot& OutSnapshot) const;

		void* GetAddress() const
		{
			return IsCurrent() ? Address.load(std::memory_order_acquire) : nullptr;
		}
		uint32 GetGeneration() const { return Generation.load(std::memory_order_acquire); }

	private:
		std::atomic<void*> Address{nullptr};
		int32 TypeId = -1;
		std::atomic<uint32> Epoch{0};
		std::atomic<uint32> Generation{1};
		std::atomic<bool> bInvalidated{false};
		mutable FCriticalSection TagMutex;
		TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe> TagAttachment;
		friend class FPointerLeaseOwner;
		friend class FScriptBorrowedPointer;
	};

	/** Unique owner-side invalidation handle; destruction invalidates all views. */
	class ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FPointerLeaseOwner
	{
	public:
		FPointerLeaseOwner() = default;
		FPointerLeaseOwner(void* Address, const FTypeToken& Token);
		~FPointerLeaseOwner();
		FPointerLeaseOwner(const FPointerLeaseOwner&) = delete;
		FPointerLeaseOwner& operator=(const FPointerLeaseOwner&) = delete;
		FPointerLeaseOwner(FPointerLeaseOwner&& Other) noexcept;
		FPointerLeaseOwner& operator=(FPointerLeaseOwner&& Other) noexcept;

		template<typename T>
		static FPointerLeaseOwner Create(T* Address, const FTypeToken& Token)
		{
			static_assert(!TIsDerivedFrom<T, UObject>::Value,
				"borrowed Foundation leases cannot target UObject values");
			return FPointerLeaseOwner(static_cast<void*>(Address), Token);
		}

		FScriptBorrowedPointer Borrow() const;
		void Invalidate();
		bool IsValid() const;
		bool AttachValidatedPointerTag(const FPointerTagWire& Wire);
		bool GetPointerTag(FPointerTagSnapshot& OutSnapshot) const;

	private:
		TSharedPtr<FPointerLeaseState, ESPMode::ThreadSafe> State;
	};

	/** Typed-at-the-script-boundary, non-owning raw pointer view. */
	class ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FScriptBorrowedPointer
	{
	public:
		FScriptBorrowedPointer() = default;
		FScriptBorrowedPointer(const FScriptBorrowedPointer& Other);
		FScriptBorrowedPointer& operator=(const FScriptBorrowedPointer& Other);
		FScriptBorrowedPointer(FScriptBorrowedPointer&&) noexcept = default;
		FScriptBorrowedPointer& operator=(FScriptBorrowedPointer&&) noexcept = default;
		~FScriptBorrowedPointer() = default;

		bool IsValid() const;
		void Reset();
		bool Equals(const FScriptBorrowedPointer& Other) const;
		void* GetAddress() const;
		/** Current address or explicitly permitted typed null; stale views are rejected.
		 * The audited owner must keep the pointee alive for the whole synchronous game-thread call.
		 * This check does not pin storage or synchronize competing native destruction.
		 */
		bool TryGetNativeArgument(const FTypeToken& Token, bool bAllowNull, void*& OutAddress) const;
		bool AttachValidatedPointerTag(const FPointerTagWire& Wire);
		bool GetPointerTag(FPointerTagSnapshot& OutSnapshot) const;
		FTypeToken GetTypeToken() const
		{
			FTypeToken Result;
			Result.TypeId = TypeId;
			Result.Epoch = Epoch;
			return Result;
		}
		uint32 GetGeneration() const { return ObservedGeneration; }

	private:
		explicit FScriptBorrowedPointer(
			const TSharedPtr<FPointerLeaseState, ESPMode::ThreadSafe>& InState);
		void SetScriptType(const FTypeToken& InToken);

		TSharedPtr<FPointerLeaseState, ESPMode::ThreadSafe> Lease;
		int32 TypeId = -1;
		uint32 Epoch = 0;
		uint32 ObservedGeneration = 0;
		friend class FPointerLeaseOwner;
		friend struct FFoundationPointerBinds;
		friend ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool InitializeBorrowedPointer(FScriptBorrowedPointer&, const FTypeToken&);
	};

	enum class EScriptPointerState : uint8
	{
		Empty,
		TypedNull,
		Live,
		Expired,
		Stale,
		OffThread,
	};

	/** Inline erased-value deleter; releases through the engine-lifetime operations cache. */
	struct ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FErasedValueDeleter
	{
		int32 TypeId = -1;
		uint32 Epoch = 0;

		void operator()(void* Address) const;
	};

	/** Move-only owner with an inline erased-value deleter; no control block. */
	struct ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FScriptUniquePointer
	{
		FScriptUniquePointer() = default;
		FScriptUniquePointer(const FScriptUniquePointer&) = delete;
		FScriptUniquePointer& operator=(const FScriptUniquePointer&) = delete;
		FScriptUniquePointer(FScriptUniquePointer&& Other) noexcept;
		FScriptUniquePointer& operator=(FScriptUniquePointer&& Other) noexcept;
		~FScriptUniquePointer() = default;

		static FScriptUniquePointer MakeDefault(const FTypeToken& Token);
		static FScriptUniquePointer MakeCopy(const FTypeToken& Token, const void* Source);

		EScriptPointerState GetState() const;
		bool IsValid() const { return GetState() == EScriptPointerState::Live; }
		bool Emplace();
		bool EmplaceCopy(const void* Source);
		/** Move-assigns from a mutable source and leaves that source typed-null on success. */
		bool MoveAssignFrom(FScriptUniquePointer& Other);
		void Reset();
		void* GetAddress() const;
		bool AttachValidatedPointerTag(const FPointerTagWire& Wire);
		bool GetPointerTag(FPointerTagSnapshot& OutSnapshot) const;
		FTypeToken GetTypeToken() const
		{
			const FErasedValueDeleter& Deleter = Owner.GetDeleter();
			return Deleter.TypeId >= 0 ? FTypeToken{Deleter.TypeId, Deleter.Epoch} : FTypeToken();
		}

	private:
		bool IsIdentityCurrent() const
		{
			const FErasedValueDeleter& Deleter = Owner.GetDeleter();
			return Deleter.TypeId >= 0 && Deleter.Epoch != 0
				&& Deleter.Epoch == GetRuntimeEpochLow();
		}

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 unique pointers cannot instantiate void [test: Foundation pointers]
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 5
		TUniquePtr<uint8, FErasedValueDeleter> Owner;
#else
		TUniquePtr<void, FErasedValueDeleter> Owner;
#endif
// SOLOAS-COMPAT-END
		friend struct FFoundationPointerBinds;
		friend ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool InitializeUniquePointer(FScriptUniquePointer&, const FTypeToken&);
	};

	/** Typed-at-the-script-boundary nullable owner backed by captured operations. */
	class ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FScriptSharedPointer
	{
	public:
		FScriptSharedPointer() = default;
		FScriptSharedPointer(const FScriptSharedPointer& Other);
		FScriptSharedPointer& operator=(const FScriptSharedPointer& Other);
		FScriptSharedPointer(FScriptSharedPointer&& Other) noexcept;
		FScriptSharedPointer& operator=(FScriptSharedPointer&& Other) noexcept;
		~FScriptSharedPointer() = default;

		static FScriptSharedPointer MakeDefault(const FTypeToken& Token);
		static FScriptSharedPointer MakeCopy(const FTypeToken& Token, const void* Source);

		bool IsValid() const;
		bool Assign(const FScriptSharedPointer& Other);
		bool Emplace();
		bool EmplaceCopy(const void* Source);
		void Reset();
		bool Equals(const FScriptSharedPointer& Other) const;
		void* GetAddress() const;
		int32 GetRefCount() const;
		bool AttachValidatedPointerTag(const FPointerTagWire& Wire);
		bool GetPointerTag(FPointerTagSnapshot& OutSnapshot) const;
		FTypeToken GetTypeToken() const
		{
			return TypeId >= 0 ? FTypeToken{TypeId, Epoch} : FTypeToken();
		}

	private:
		/** Inline header currency: an integer identity plus a low-32 epoch compare. */
		bool IsIdentityCurrent() const
		{
			return TypeId >= 0 && Epoch != 0 && Epoch == GetRuntimeEpochLow();
		}

		TSharedPtr<void, ESPMode::ThreadSafe> Owner;
		int32 TypeId = -1;
		uint32 Epoch = 0;
		friend struct FFoundationPointerBinds;
		friend class FScriptWeakPointer;
		friend ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool InitializeSharedPointer(FScriptSharedPointer&, const FTypeToken&);
		friend ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ImportTrustedNativeSharedOwner(
			FScriptSharedPointer&, const FTypeToken&, TSharedPtr<void, ESPMode::ThreadSafe>&&);
		friend ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool InitializeUniquePointer(FScriptUniquePointer&, const FTypeToken&);
	};

	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool InitializeSharedPointer(FScriptSharedPointer& Pointer, const FTypeToken& Token);

	/** Validate an audited reflected pointee against its current script value type. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ResolveTrustedNativeSharedSubtype(
		const TCHAR* ScriptName, const UScriptStruct* Struct, SIZE_T Size, SIZE_T Alignment, FTypeToken& OutToken);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void ThrowNativeSharedReturnError();

	template<typename T>
	FScriptSharedPointer WrapTrustedNativeSharedReturn(TSharedPtr<T, ESPMode::ThreadSafe> Owner,
		const TCHAR* ScriptName, const UScriptStruct* Struct)
	{
		static_assert(!TIsDerivedFrom<T, UObject>::Value && !std::is_const_v<T> && !std::is_volatile_v<T>,
			"Shared return requires a mutable native value subtype");
		FScriptSharedPointer Result;
		FTypeToken Token;
		if (ResolveTrustedNativeSharedSubtype(ScriptName, Struct, sizeof(T), alignof(T), Token))
		{
			if (Owner.IsValid())
			{
				if (ImportTrustedNativeSharedOwner(Result, Token, StaticCastSharedPtr<void>(MoveTemp(Owner))))
				{
					return Result;
				}
			}
			else if (Owner.GetSharedReferenceCount() == 0 && InitializeSharedPointer(Result, Token))
			{
				return Result;
			}
		}
		// A null alias may still own an object; it is not a typed empty pointer.
		ThrowNativeSharedReturnError();
		return Result;
	}

	template<typename T>
	FScriptSharedPointer WrapTrustedNativeSharedReturn(const TSharedRef<T, ESPMode::ThreadSafe>& Owner,
		const TCHAR* ScriptName, const UScriptStruct* Struct)
	{
		return WrapTrustedNativeSharedReturn(TSharedPtr<T, ESPMode::ThreadSafe>(Owner), ScriptName, Struct);
	}

	/** Non-owning weak view of a Foundation shared pointer control block. */
	class ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FScriptWeakPointer
	{
	public:
		FScriptWeakPointer() = default;
		FScriptWeakPointer(const FScriptWeakPointer& Other);
		FScriptWeakPointer& operator=(const FScriptWeakPointer& Other);
		FScriptWeakPointer(FScriptWeakPointer&&) noexcept = default;
		FScriptWeakPointer& operator=(FScriptWeakPointer&&) noexcept = default;
		~FScriptWeakPointer() = default;

		static FScriptWeakPointer FromShared(const FScriptSharedPointer& Shared);

		EScriptPointerState GetState() const;
		bool IsValid() const { return GetState() == EScriptPointerState::Live; }
		bool IsExpired() const { return GetState() == EScriptPointerState::Expired; }
		bool IsStale() const { return GetState() == EScriptPointerState::Stale; }
		FScriptSharedPointer Pin() const;
		void Reset();
		bool AttachValidatedPointerTag(const FPointerTagWire& Wire);
		bool GetPointerTag(FPointerTagSnapshot& OutSnapshot) const;
		FTypeToken GetTypeToken() const
		{
			return TypeId >= 0 ? FTypeToken{TypeId, GetCapturedEpoch()} : FTypeToken();
		}

	private:
		/** The captured epoch occupies the low 31 bits; bit 31 records bHadOwner. */
		static constexpr uint32 EpochMask = 0x7FFFFFFFu;
		static constexpr uint32 HadOwnerFlag = 0x80000000u;

		uint32 GetCapturedEpoch() const { return EpochAndFlags & EpochMask; }
		bool HadOwner() const { return (EpochAndFlags & HadOwnerFlag) != 0; }
		bool IsIdentityCurrent() const
		{
			return TypeId >= 0 && GetCapturedEpoch() != 0
				&& GetCapturedEpoch() == (GetRuntimeEpochLow() & EpochMask);
		}

		TWeakPtr<void, ESPMode::ThreadSafe> Weak;
		int32 TypeId = -1;
		uint32 EpochAndFlags = 0;
		friend ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool InitializeWeakPointer(FScriptWeakPointer&, const FTypeToken&);
	};

	static_assert(sizeof(FScriptSharedPointer) == 24,
		"FScriptSharedPointer must stay an erased owner plus integer identity");
	static_assert(sizeof(FScriptWeakPointer) == 24,
		"FScriptWeakPointer must stay an erased weak view plus integer identity");
	static_assert(sizeof(FScriptUniquePointer) == 16,
		"FScriptUniquePointer must stay a unique pointer plus inline integer deleter");
	static_assert(sizeof(FScriptBorrowedPointer) <= 32,
		"FScriptBorrowedPointer must stay a lease plus integer identity and generation");

	/** Initializes a script wrapper's captured subtype metadata. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool InitializeBorrowedPointer(FScriptBorrowedPointer& Pointer, const FTypeToken& Token);

	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void ThrowNativeBorrowError();

	/** For non-null results the native domain must supply its existing lease, never a new lease for an arbitrary address. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FScriptBorrowedPointer WrapTrustedNativeBorrowedReturn(
		void* NativeAddress, const FTypeToken& Token, const FPointerLeaseOwner* Owner);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool InitializeWeakPointer(FScriptWeakPointer& Pointer, const FTypeToken& Token);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool InitializeUniquePointer(FScriptUniquePointer& Pointer, const FTypeToken& Token);
}
