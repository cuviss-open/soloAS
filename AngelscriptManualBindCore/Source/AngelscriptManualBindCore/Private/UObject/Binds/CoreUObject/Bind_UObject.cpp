// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// ToFAny is implemented through the Foundation FAny surface (FAny is owned and
// bound by AngelscriptManualBindCoreFoundation). ToFSharedPtrAny is intentionally
// skipped: the Foundation FSharedPtrAny only supports non-UObject erased
// values, so no supported UObject construction route exists yet.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "UObject/Object.h"

#include "AngelscriptManualBindCoreFoundationAny.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UObject_Addon((int32)FAngelscriptBinds::EOrder::Late + 101, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UObject");
	ThisBind.Method("UFunction FindFunction(FName InName) const", [](const UObject* Object, FName InName) { return Object->FindFunction(InName); });
	ThisBind.Method("UFunction FindFunctionChecked(FName InName) const", [](const UObject* Object, FName InName) { return Object->FindFunctionChecked(InName); });
	ThisBind.Method("void MarkAsGarbage()", [](UObject* Object) { Object->MarkAsGarbage(); });
	ThisBind.Method("void ClearGarbage()", [](UObject* Object) { Object->ClearGarbage(); });

	// not work implicitly now because UObject register as Reference. but we can write bool(Obj)
	ThisBind.Method("bool opImplConv() const", [](const UObject* Ptr)
	{
		return Ptr != nullptr;
	});
	ThisBind.Method("bool opImplCast() const", [](const UObject* Ptr)
	{
		return Ptr != nullptr;
	});

	ThisBind.Method("FAny ToFAny(bool bStrong = false) const", [](const UObject* This, bool bStrong)
	{
		FAny Result;
		if (This == nullptr)
		{
			return Result;
		}

		UClass* Class = This->GetClass();
		AngelscriptAutoBind::Foundation::FTypeSnapshot Snapshot;
		if (!AngelscriptAutoBind::Foundation::ResolveTypeByUStruct(Class, Snapshot) || !Snapshot.Token.IsValid())
		{
			return Result;
		}

		if (bStrong)
		{
			Result.SetStrongObject(Snapshot.Token, Class, const_cast<UObject*>(This));
		}
		else
		{
			Result.SetWeakObject(Snapshot.Token, Class, const_cast<UObject*>(This));
		}
		return Result;
	});
});
