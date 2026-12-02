// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptManualBindCoreFoundationPointers.h"
#include "AngelscriptManualBindCoreFoundationSDK.h"

namespace AngelscriptAutoBind::Foundation
{
	/** Runtime callbacks used only by Foundation's formal pointer templates. */
	struct FFoundationPointerBinds
	{
		static bool ValidateTemplate(asITypeInfo* TemplateType, asCString* ErrorMessage);
		static bool ResolveTemplateToken(asCObjectType* Meta, FTypeToken& OutToken);
		static void ConstructRaw(FScriptBorrowedPointer& Value, asCObjectType* Meta);
		static void CopyConstructRaw(FScriptBorrowedPointer& Value, asCObjectType* Meta, const FScriptBorrowedPointer& Other);
		static void DestructRaw(FScriptBorrowedPointer& Value, asCObjectType* Meta);
		static FScriptBorrowedPointer& AssignRaw(FScriptBorrowedPointer& Value, asCObjectType* Meta, const FScriptBorrowedPointer& Other);
		static bool IsValidRaw(const FScriptBorrowedPointer& Value, asCObjectType* Meta);
		static void ResetRaw(FScriptBorrowedPointer& Value, asCObjectType* Meta);
		static bool EqualsRaw(const FScriptBorrowedPointer& Value, asCObjectType* Meta, const FScriptBorrowedPointer& Other);
		static bool NotEqualsRaw(const FScriptBorrowedPointer& Value, asCObjectType* Meta, const FScriptBorrowedPointer& Other);
		static void* GetRaw(const FScriptBorrowedPointer& Value, asCObjectType* Meta);

		static void ConstructShared(FScriptSharedPointer& Value, asCObjectType* Meta);
		static void CopyConstructShared(FScriptSharedPointer& Value, asCObjectType* Meta, const FScriptSharedPointer& Other);
		static void DestructShared(FScriptSharedPointer& Value, asCObjectType* Meta);
		static FScriptSharedPointer& AssignShared(FScriptSharedPointer& Value, asCObjectType* Meta, const FScriptSharedPointer& Other);
		static bool IsValidShared(const FScriptSharedPointer& Value, asCObjectType* Meta);
		static void ResetShared(FScriptSharedPointer& Value, asCObjectType* Meta);
		static bool EqualsShared(const FScriptSharedPointer& Value, asCObjectType* Meta, const FScriptSharedPointer& Other);
		static bool NotEqualsShared(const FScriptSharedPointer& Value, asCObjectType* Meta, const FScriptSharedPointer& Other);
		static void EmplaceShared(FScriptSharedPointer& Value, asCObjectType* Meta);
		static void EmplaceSharedCopy(FScriptSharedPointer& Value, asCObjectType* Meta, void* Source);
		static void* GetShared(FScriptSharedPointer& Value, asCObjectType* Meta);
		static int32 GetSharedRefCount(const FScriptSharedPointer& Value, asCObjectType* Meta);

		static void ConstructWeak(FScriptWeakPointer& Value, asCObjectType* Meta);
		static void ConstructWeakFromShared(
			FScriptWeakPointer& Value,
			asCObjectType* Meta,
			const FScriptSharedPointer& Shared);
		static void CopyConstructWeak(
			FScriptWeakPointer& Value,
			asCObjectType* Meta,
			const FScriptWeakPointer& Other);
		static void DestructWeak(FScriptWeakPointer& Value, asCObjectType* Meta);
		static FScriptWeakPointer& AssignWeak(
			FScriptWeakPointer& Value,
			asCObjectType* Meta,
			const FScriptWeakPointer& Other);
		static bool IsValidWeak(const FScriptWeakPointer& Value, asCObjectType* Meta);
		static bool IsExpiredWeak(const FScriptWeakPointer& Value, asCObjectType* Meta);
		static FScriptSharedPointer PinWeak(const FScriptWeakPointer& Value, asCObjectType* Meta);
		static void ResetWeak(FScriptWeakPointer& Value, asCObjectType* Meta);

		static void ConstructUnique(FScriptUniquePointer& Value, asCObjectType* Meta);
		static void DestructUnique(FScriptUniquePointer& Value, asCObjectType* Meta);
		static bool IsValidUnique(const FScriptUniquePointer& Value, asCObjectType* Meta);
		static void EmplaceUnique(FScriptUniquePointer& Value, asCObjectType* Meta);
		static void EmplaceUniqueCopy(FScriptUniquePointer& Value, asCObjectType* Meta, void* Source);
		static void MoveAssignUnique(
			FScriptUniquePointer& Value,
			asCObjectType* Meta,
			FScriptUniquePointer& Other);
		static void* GetUnique(FScriptUniquePointer& Value, asCObjectType* Meta);
		static void ResetUnique(FScriptUniquePointer& Value, asCObjectType* Meta);
	};

	/**
	 * One-time validation that a subtype token has current value operations;
	 * used by template validation, never by the hot thunk path.
	 */
	bool HasCurrentPointerSubtypeOperations(const FTypeToken& Token);
}
