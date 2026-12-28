// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreRegistry.h"
#include "AngelscriptBinds.h"
#include "Shared/ManualBindHelpers.h"
#include "Textures/SlateIcon.h"

// Native sizeof/alignment, copy, destruction and C++ form reuse the public helper.
MANUAL_DETAIL_DECLARE_PLAIN_TYPE(FSlateIcon, TManualCppType)

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FSlateIcon_Declaration(
    (int32)FAngelscriptBinds::EOrder::Early + 1, [] {
    using namespace AngelscriptAutoBind;
    const auto& Registry = FAutoBindRegistry::Get();
    if (!Registry.IsEnabled()
        || Registry.GetModuleMode(FName(TEXT("SlateCore"))) != EAutoBindModuleMode::Direct) return;
    FBindFlags Flags;
    Flags.bPOD = false;
    auto FSlateIcon_ = FAngelscriptBinds::ValueClass<FSlateIcon>("FSlateIcon", Flags);
    FAngelscriptType::Register(FSlateIcon_, new FManualAngelscriptType_FSlateIcon());
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FSlateIcon_Lifecycle(
    (int32)FAngelscriptBinds::EOrder::Late + 1, [] {
    using namespace AngelscriptAutoBind;
    const auto& Registry = FAutoBindRegistry::Get();
    if (!Registry.IsEnabled()
        || Registry.GetModuleMode(FName(TEXT("SlateCore"))) != EAutoBindModuleMode::Direct) return;
    auto ThisBind = FAngelscriptBinds::ExistingClass("FSlateIcon");
    ThisBind.Constructor("void f()", [](FSlateIcon* Address) { new(Address) FSlateIcon(); });
    ThisBind.Constructor("void f(const FSlateIcon& Other)", [](FSlateIcon* Address, const FSlateIcon& Other) {
        new(Address) FSlateIcon(Other);
    });
    ThisBind.Constructor("void f(FName StyleSetName, FName StyleName, FName SmallStyleName)",
        [](FSlateIcon* Address, FName StyleSetName, FName StyleName, FName SmallStyleName) {
            new(Address) FSlateIcon(StyleSetName, StyleName, SmallStyleName);
        });
    ThisBind.Destructor("void f()", [](FSlateIcon* Address) { Address->~FSlateIcon(); });
    ThisBind.Method("FSlateIcon& opAssign(const FSlateIcon& Other)",
        [](FSlateIcon* Address, const FSlateIcon& Other) -> FSlateIcon* {
            *Address = Other;
            return Address;
        });
});
