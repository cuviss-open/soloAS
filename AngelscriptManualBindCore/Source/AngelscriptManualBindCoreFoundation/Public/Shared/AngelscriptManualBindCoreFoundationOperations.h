// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptManualBindCoreFoundationTypes.h"

namespace AngelscriptAutoBind::Foundation
{
	struct FTypeOperationState;

	/** Compact epoch-pinned lifecycle operation lease; an integer pair, no allocation. */
	class ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FTypeOperationHandle
	{
	public:
		FTypeOperationHandle() = default;

		/** True when the lease carries a type identity; it does not imply current-epoch usability. */
		bool IsValid() const { return TypeId >= 0 && Epoch != 0; }

		int32 GetTypeId() const { return TypeId; }
		uint32 GetEpoch() const { return Epoch; }

	private:
		int32 TypeId = -1;
		uint32 Epoch = 0;
		friend void SetTypeOperationIdentity(
			FTypeOperationHandle& Handle,
			int32 InTypeId,
			uint32 InEpoch);
	};
	static_assert(sizeof(FTypeOperationHandle) == 8, "FTypeOperationHandle must stay an integer pair");

	struct FTypeOperationsSnapshot
	{
		EFoundationQueryStatus Status = EFoundationQueryStatus::Invalid;
		FTypeToken Token;
		uint64 Epoch = 0;
		int32 ValueSize = 0;
		int32 ValueAlignment = 0;
		bool bCanConstruct = false;
		bool bNeedConstruct = false;
		bool bCanCopy = false;
		bool bNeedCopy = false;
		bool bCanDestruct = false;
		bool bNeedDestruct = false;

		/** True when the captured type can be safely created and destroyed. */
		bool IsLifecycleComplete() const
		{
			return Status == EFoundationQueryStatus::Ready && Token.IsValid()
				&& Epoch != 0 && ValueSize > 0 && ValueAlignment > 0
				&& bCanConstruct && bCanDestruct;
		}

		/** True when lifecycle operations and value copying are all available. */
		bool IsCopyComplete() const
		{
			return IsLifecycleComplete() && bCanCopy;
		}

		/** Backward-compatible all-operations predicate; copying is included. */
		bool IsComplete() const
		{
			return IsCopyComplete();
		}
	};

	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool AcquireTypeOperations(
		const FTypeToken& Token,
		FTypeOperationHandle& OutHandle,
		FTypeOperationsSnapshot& OutSnapshot);
	/** Resolves a numeric Runtime type id only on the current game-thread epoch. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ResolveTypeById(
		int32 TypeId,
		FTypeSnapshot& OutSnapshot);
	/** Checks the captured operation lease without exposing its Runtime usage. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool IsTypeOperationCurrent(
		const FTypeOperationHandle& Handle);
	/** Checks a captured operation lease against the exact current token. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool IsTypeOperationForToken(
		const FTypeOperationHandle& Handle,
		const FTypeToken& Token);
	/** Destination must be raw, correctly aligned storage; destroy each success exactly once. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool Construct(
		const FTypeOperationHandle& Handle,
		void* Destination);
	/** Source and Destination must be distinct, raw, correctly aligned storage; copy support is required. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool CopyConstruct(
		const FTypeOperationHandle& Handle,
		const void* Source,
		void* Destination);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool Destruct(
		const FTypeOperationHandle& Handle,
		void* Address);
	/**
	 * Owner deleter uses captured strategy without re-querying the current engine or TypeId.
	 * Final release may occur on the releasing thread; callers must obey the value type's
	 * destructor thread-affinity requirements. This is a deliberate diagnostic exception;
	 * creation and ordinary operations remain game-thread-only.
	 */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API TSharedPtr<void, ESPMode::ThreadSafe> MakeSharedDefault(
		const FTypeOperationHandle& Handle);
	/** Requires a current lifecycle lease with copy support; failure leaves no owner. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API TSharedPtr<void, ESPMode::ThreadSafe> MakeSharedCopy(
		const FTypeOperationHandle& Handle,
		const void* Source);
	/** Thread-safe diagnostic exception; creation and ordinary operations remain game-thread-only. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API int32 GetLiveOperationOwnerCount();
	/** Development diagnostic: live owner counts grouped by type id; empty in shipping. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FString GetLiveOperationOwnerBreakdown();

}
