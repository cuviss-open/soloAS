// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Runtime Bind_UDataTable.cpp already binds FDataTableRowHandle methods
// (IsNull / opEquals / ToDebugString / GetRow) but no two-argument
// constructor; this constructor is a net addition (dedup 2.7).
#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "Engine/DataTable.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FDataTableRowHandle((int32)FAngelscriptBinds::EOrder::Late + 100,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FDataTableRowHandle");

	ThisBind.Constructor("void f(const UDataTable InDataTable, const FName InName)" , [](FDataTableRowHandle* Address, const UDataTable* InDataTable, const FName InName)
	{
		new(Address) FDataTableRowHandle();
		Address->DataTable = InDataTable;
		Address->RowName = InName;
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FDataTableRowHandle");
});
