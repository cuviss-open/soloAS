// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "Engine/DataTable.h"
#include "DataTableUtils.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UDataTable_ImportExport(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("UDataTable");
#if WITH_EDITOR
	Bind.Method("FString GetTableAsString() const", [](const UDataTable* Table) { return Table->GetTableAsString(EDataTableExportFlags::None); });
	Bind.Method("FString GetTableAsCSV() const", [](const UDataTable* Table) { return Table->GetTableAsCSV(EDataTableExportFlags::None); });
	Bind.Method("FString GetTableAsJSON() const", [](const UDataTable* Table) { return Table->GetTableAsJSON(EDataTableExportFlags::None); });
	Bind.Method("bool CopyImportOptions(const UDataTable SourceTable)", [](UDataTable* Table, const UDataTable* SourceTable)
	{
		return Table->CopyImportOptions(const_cast<UDataTable*>(SourceTable));
	});
#endif
	Bind.Method("TArray<FString> CreateTableFromCSVString(const FString& InString)", [](UDataTable* Table, const FString& InString) { return Table->CreateTableFromCSVString(InString); });
	Bind.Method("TArray<FString> CreateTableFromJSONString(const FString& InString)", [](UDataTable* Table, const FString& InString) { return Table->CreateTableFromJSONString(InString); });
	Bind.Method("TArray<FString> CreateTableFromOtherTable(const UDataTable InTable)", [](UDataTable* Table, const UDataTable* InTable) { return Table->CreateTableFromOtherTable(InTable); });
	Bind.Method("void ChangeRowStruct(const UScriptStruct InStruct)", [](UDataTable* Table, const UScriptStruct* InStruct)
	{
		Table->RowStruct = TObjectPtr<UScriptStruct>(const_cast<UScriptStruct*>(InStruct));
	});
});
