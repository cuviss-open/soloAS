// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptManualBindCoreFoundationOperations.h"
#include "AngelscriptType.h"

namespace AngelscriptAutoBind::Foundation
{
	struct FTypeOperationState
	{
		FAngelscriptTypeUsage Usage;
		int32 TypeId = -1;
		uint32 Epoch = 0;
		int32 ValueSize = 0;
		int32 ValueAlignment = 0;
		bool bCanConstruct = false;
		bool bNeedConstruct = false;
		bool bCanCopy = false;
		bool bNeedCopy = false;
		bool bCanDestruct = false;
		bool bNeedDestruct = false;

		bool IsLifecycleComplete() const
		{
			return TypeId >= 0 && Epoch != 0 && ValueSize > 0 && ValueAlignment > 0
				&& bCanConstruct && bCanDestruct;
		}

		bool IsCopyComplete() const
		{
			return IsLifecycleComplete() && bCanCopy;
		}

		bool IsComplete() const
		{
			return IsCopyComplete();
		}

		void ConstructValue(void* Destination) const
		{
			if (bNeedConstruct)
			{
				Usage.ConstructValue(Destination);
			}
			else
			{
				FMemory::Memzero(Destination, ValueSize);
			}
		}

		bool CopyValue(const void* Source, void* Destination) const
		{
			if (!bCanCopy || Source == nullptr || Destination == nullptr)
			{
				return false;
			}
			if (bNeedCopy)
			{
				Usage.CopyValue(const_cast<void*>(Source), Destination);
			}
			else
			{
				FMemory::Memcpy(Destination, Source, ValueSize);
			}
			return true;
		}

		void DestructValue(void* Address) const
		{
			if (bNeedDestruct)
			{
				Usage.DestructValue(Address);
			}
		}
	};

	/**
	 * Looks up the cached operation entry for a handle without building anything.
	 * Entries are engine-lifetime and never freed, so the returned pointer stays
	 * valid; callers must still check epoch currency before operating.
	 */
	const FTypeOperationState* GetTypeOperationState(const FTypeOperationHandle& Handle);
	/**
	 * Game-thread lazy resolve: returns the cached entry for the current epoch,
	 * building or rebuilding it when missing or stale. Replaced entries are
	 * deliberately leaked because erased owner deleters may still reference them.
	 */
	const FTypeOperationState* ResolveTypeOperations(int32 TypeId, uint32 Epoch);
	/**
	 * Deleter entry point for erased unique owners; safe on any thread. On a stale
	 * epoch the payload destructor is abandoned fail-soft instead of running a
	 * dead destructor, but the shell allocation and the owner accounting are
	 * always released.
	 */
	void DestroyErasedValue(int32 TypeId, uint32 Epoch, void* Address);
	void SetTypeOperationIdentity(FTypeOperationHandle& Handle, int32 InTypeId, uint32 InEpoch);
	/** Erased owner creation straight from the cache; requires an active game-thread entry. */
	TSharedPtr<void, ESPMode::ThreadSafe> MakeSharedValueDefault(int32 TypeId, uint32 Epoch);
	TSharedPtr<void, ESPMode::ThreadSafe> MakeSharedValueCopy(
		int32 TypeId,
		uint32 Epoch,
		const void* Source);
	/**
	 * Raw erased allocation for script unique owners; requires an active
	 * game-thread entry. Success is paired with exactly one DestroyErasedValue
	 * call from the inline deleter.
	 */
	void* CreateUniqueValueDefault(int32 TypeId, uint32 Epoch);
	void* CreateUniqueValueCopy(int32 TypeId, uint32 Epoch, const void* Source);
	void SealTypeOperations();
	void InitializeTypeOperations();
}
