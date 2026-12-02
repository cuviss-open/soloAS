// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "Blueprint/WidgetTree.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UWidgetTree_Operations(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("UWidgetTree");
	Bind.Method("UWidget FindWidget(const FName& Name) const", [](const UWidgetTree* Tree, const FName& Name) { return Tree->FindWidget(Name); });
	Bind.Method("bool RemoveWidget(UWidget Widget)", [](UWidgetTree* Tree, UWidget* Widget) { return Tree->RemoveWidget(Widget); });
	Bind.Method("void GetAllWidgets(TArray<UWidget>& Widgets) const", [](const UWidgetTree* Tree, TArray<UWidget*>& Widgets) { Tree->GetAllWidgets(Widgets); });
	Bind.Method("void GetSlotNames(TArray<FName>& SlotNames) const", [](const UWidgetTree* Tree, TArray<FName>& SlotNames) { Tree->GetSlotNames(SlotNames); });
	Bind.Method("UWidget GetContentForSlot(FName SlotName) const", [](const UWidgetTree* Tree, FName SlotName) { return Tree->GetContentForSlot(SlotName); });
	Bind.Method("void SetContentForSlot(FName SlotName, UWidget Content)", [](UWidgetTree* Tree, FName SlotName, UWidget* Content) { Tree->SetContentForSlot(SlotName, Content); });
	Bind.Method("UWidget GetRootWidget() const", [](const UWidgetTree* Tree) -> UWidget* { return Tree->RootWidget; });
});
