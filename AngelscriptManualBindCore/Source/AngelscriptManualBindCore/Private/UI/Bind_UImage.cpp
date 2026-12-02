// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "Components/Image.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UImage_GetBrushRef(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("UImage");
	Bind.Method("FSlateBrush GetBrushRef() const", [](const UImage* Image) -> FSlateBrush
	{
		return Image->GetBrush();
	});
});
