// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

namespace AngelscriptAutoBind::Foundation
{
	/**
	 * Opaque Core-issued handle. Foundation only validates the non-zero wire
	 * shape and retains/propagates the values; Core owns the session capability
	 * table that gives them meaning.
	 */
	struct FPointerTagWire
	{
		uint64 Session = 0;
		uint64 Capability = 0;
		uint64 Epoch = 0;

		bool IsWellFormed() const
		{
			return Session != 0 && Capability != 0 && Epoch != 0;
		}
	};

	struct FPointerTagSnapshot;

	/**
	 * Immutable attachment slot shared by wrappers that refer to one pointer
	 * value. This is storage for an opaque handle, not a Core identity proof.
	 */
	struct ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FPointerTagAttachment
	{
	private:
		uint64 Session = 0;
		uint64 Capability = 0;
		uint64 Epoch = 0;

		friend ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool MakePointerTagAttachment(
			const FPointerTagWire& Wire,
			TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe>& OutAttachment);
		friend ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool MakePointerTagSnapshot(
			const TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe>& Attachment,
			FPointerTagSnapshot& OutSnapshot);
	};

	/** Value snapshot returned to consumers; it contains no Runtime or SDK handle. */
	struct ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FPointerTagSnapshot
	{
		FPointerTagWire Wire;
		bool bWellFormed = false;

		bool IsWellFormed() const { return bWellFormed; }
	};

	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ValidatePointerTagWire(const FPointerTagWire& Wire);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool MakePointerTagAttachment(
		const FPointerTagWire& Wire,
		TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe>& OutAttachment);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool MakePointerTagSnapshot(
		const TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe>& Attachment,
		FPointerTagSnapshot& OutSnapshot);
}
