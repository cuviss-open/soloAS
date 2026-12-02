// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Batch B7i scope: the two list-entry BlueprintFunctionLibraries (inventory
// entry 129), carried over verbatim per the review-129 verdict.
//
// Review-129 justification for the verbatim carry-over (retained as evidence):
//  - const_cast in ToEntryInterface exists only to satisfy the non-const
//    UObject* parameter shape of TScriptInterface::SetObject; it is a
//    signature requirement, not a semantic one. All three downstream
//    forwards (IsListItemSelected / IsListItemExpanded / GetOwningListView)
//    are read-only queries through IUserListEntry, so the non-const pointer
//    never produces a write and the code is observationally const-correct.
//    TScriptInterface itself holds no ownership (weak semantics), so GC is
//    unaffected.
//  - Cast<IUserListEntry> / Cast<IUserObjectListEntry> only succeed for
//    widgets that natively implement the interface (an origin-inherent
//    limitation, kept verbatim): script- or BP-only implementers hit the
//    graceful false/nullptr early-out instead of crashing.
// Dependency note: UCommonUserWidget lives in the stock CommonUI plugin
// module (EnabledByDefault=false); the verification project must enable the
// CommonUI plugin (handled by the parent task's Build.cs / project setup).
#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "Blueprint/IUserListEntry.h"
#include "Blueprint/IUserObjectListEntry.h"

#include "ListEntryLibrary.generated.h"

/** Static library to supply "for free" functionality to widgets that implement IUserListEntry */
UCLASS()
class ANGELSCRIPTCOMMONUIBINDINGS_API USoloUserListEntryLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static bool ToEntryInterface(const UCommonUserWidget* UserListEntry, TScriptInterface<IUserListEntry>& EntryInterface)
	{
		if (!UserListEntry) return false;

		UCommonUserWidget* NonConst = const_cast<UCommonUserWidget*>(UserListEntry);

		IUserListEntry* InterfacePtr = Cast<IUserListEntry>(NonConst);
		if (!InterfacePtr)
		{
			return false;
		}

		EntryInterface.SetObject(NonConst);
		EntryInterface.SetInterface(InterfacePtr);

		return true;
	}
	/**
	 * Returns true if the item represented by this entry is currently selected in the owning list view.
	 * @param UserListEntry Note: Visually not transmitted, but this defaults to "self". No need to hook up if calling internally.
	 */
	UFUNCTION(BlueprintPure, Category = UserListEntry, meta = (DefaultToSelf = UserListEntry))
	static   bool IsListItemSelected(const UCommonUserWidget* UserListEntry)
	{
		TScriptInterface<IUserListEntry> EntryInterface;
		if (!ToEntryInterface(UserListEntry, EntryInterface)) return false;
		return UUserListEntryLibrary::IsListItemSelected(EntryInterface);
	};

	/**
	 * Returns true if the item represented by this entry is currently expanded and showing its children. Tree view entries only.
	 * @param UserListEntry Note: Visually not transmitted, but this defaults to "self". No need to hook up if calling internally.
	 */
	UFUNCTION(BlueprintPure, Category = UserListEntry, meta = (DefaultToSelf = UserListEntry))
	static   bool IsListItemExpanded(const UCommonUserWidget* UserListEntry)
	{
		TScriptInterface<IUserListEntry> EntryInterface;
		if (!ToEntryInterface(UserListEntry, EntryInterface)) return false;
		return UUserListEntryLibrary::IsListItemExpanded(EntryInterface);
	};

	/**
	 * Returns the list view that contains this entry.
	 * @param UserListEntry Note: Visually not transmitted, but this defaults to "self". No need to hook up if calling internally.
	 */
	UFUNCTION(BlueprintPure, Category = UserListEntry, meta = (DefaultToSelf = UserListEntry))
	static   UListViewBase* GetOwningListView(const UCommonUserWidget* UserListEntry)
	{
		TScriptInterface<IUserListEntry> EntryInterface;
		if (!ToEntryInterface(UserListEntry, EntryInterface)) return nullptr;
		return UUserListEntryLibrary::GetOwningListView(EntryInterface);
	};
};

/** Static library to supply "for free" functionality to widgets that implement IUserListEntry */
UCLASS()
class ANGELSCRIPTCOMMONUIBINDINGS_API USoloUserObjectListEntryLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static bool ToEntryInterface(const UCommonUserWidget* UserListEntry, TScriptInterface<IUserObjectListEntry>& EntryInterface)
	{
		if (!UserListEntry) return false;

		UCommonUserWidget* NonConst = const_cast<UCommonUserWidget*>(UserListEntry);

		IUserObjectListEntry* InterfacePtr = Cast<IUserObjectListEntry>(NonConst);
		if (!InterfacePtr)
		{
			return false;
		}

		EntryInterface.SetObject(NonConst);
		EntryInterface.SetInterface(InterfacePtr);

		return true;
	}
	/**
	 * Returns the item in the owning list view that this entry is currently assigned to represent.
	 * @param UserObjectListEntry Note: Visually not transmitted, but this defaults to "self". No need to hook up if calling internally.
	 */
	UFUNCTION(BlueprintPure, Category = UserObjectListEntry, meta = (DefaultToSelf = UserObjectListEntry))
	static  UObject* GetListItemObject(const UCommonUserWidget* UserObjectListEntry)
	{
		TScriptInterface<IUserObjectListEntry> EntryInterface;
		if (!ToEntryInterface(UserObjectListEntry, EntryInterface)) return nullptr;
		return UUserObjectListEntryLibrary::GetListItemObject(EntryInterface);
	};
};
