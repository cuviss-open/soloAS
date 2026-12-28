// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The wrapper-mirror half of the origin file is intentionally not migrated
// (mirror forms are excluded from the B1 scope per the migration ledger).

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "Misc/DataValidation.h"

#include "Shared/ManualBindHelpers.h"

// FDataValidationContext inherits FNoncopyable, so the registered
// FAngelscriptType must not offer construct/copy; the script constructor
// below is bound explicitly, exactly like the original implementation.
namespace
{
struct FDataValidationContextAngelscriptType
	: TManualCppType_WithoutConstruct_WithoutCopy<FDataValidationContext>
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override
	{
		return TEXT("FDataValidationContext");
	}

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FAngelscriptType::FCppForm& OutCppForm) const override
	{
		OutCppForm.CppType = GetAngelscriptTypeName(Usage);
		OutCppForm.CppHeader = TEXT("#include \"Misc/DataValidation.h\"");
		return true;
	}
};
}

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FDataValidationContext_Declaration(
	static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, []
{
	FBindFlags Flags;
	Flags.bPOD = false;
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ValueClass<FDataValidationContext>("FDataValidationContext", Flags);
	FAngelscriptType::Register(ThisBind, new FDataValidationContextAngelscriptType());
	FAngelscriptDocs::AddUnrealDocumentationForType(ThisBind.GetTypeId(), TEXT(""));
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FDataValidationContext((int32)FAngelscriptBinds::EOrder::Late + 100, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FDataValidationContext");

	ThisBind.Constructor("void f()", [](FDataValidationContext* Address)
	{
		new(Address) FDataValidationContext();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FDataValidationContext");

	// keep-with-fix: the origin registered no destructor, so every script-side
	// value leaked its FText arrays. Register the destructor the type requires.
	ThisBind.Destructor("void f()", [](FDataValidationContext* Address)
	{
		Address->~FDataValidationContext();
	});

	ThisBind.Method("void AddWarning(const FText& Text)", [](FDataValidationContext& ThisStruct, const FText& Text)
	{
		ThisStruct.AddWarning(Text);
	});

	ThisBind.Method("void AddError(const FText& Text)", [](FDataValidationContext& ThisStruct, const FText& Text)
	{
		ThisStruct.AddError(Text);
	});
});
