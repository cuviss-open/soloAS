// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B7h border event face (inventory 127): the four Bind/Unbind pairs
// around the UBorder OnMouseButton{Down,Up,Move,DoubleClick}Event delegate
// properties (FOnPointerEvent UPROPERTYs, Border.h:97-103).
// The eight function bodies are verbatim
// (Object->OnMouseButton*Event.BindUFunction(InObject, InFunctionName) and
// Object->OnMouseButton*Event.Clear()); the AS-visible names are unchanged.
//
// KEEP-WITH-FIX EVIDENCE (127: dropped duplicate delegate declarations):
// The origin header included Components/Widget.h and then re-declared
//     DECLARE_DYNAMIC_DELEGATE_RetVal(FEventReply, FOnReply);
//     DECLARE_DYNAMIC_DELEGATE_RetVal_TwoParams(FEventReply, FOnPointerEvent,
//         FGeometry, MyGeometry, const FPointerEvent&, MouseEvent);
// which are verbatim-identical to the engine's own global declarations at
// Components/Widget.h:253-254 (verified against the UE-AS fork 5.7 tree). Any
// translation unit including the origin header therefore fails with a class
// redefinition. A full-tree grep of the origin plugin shows the header has
// zero includers (an orphan header that never entered a compile unit), which
// is the only reason original project shipped it. The two lines are removed here and the
// engine types are used directly; the function bodies never referenced the
// local declarations anyway.
// The origin also carried four comment-corpse UFUNCTION signature samples
// (On_Border_MouseButtonDown/Up/Move/DoubleClick); per the batch corpse
// disposition they stay in the origin and are not carried over. Their
// signature (FGeometry, const FPointerEvent&) -> FEventReply matches the
// engine FOnPointerEvent delegate; FEventReply is the USTRUCT defined in
// Components/SlateWrapperTypes.h:128 and all three types are already bound
// in the Runtime (Bind_InputEvents.cpp FPointerEvent/FEventReply,
// Bind_FGeometry.cpp FGeometry).
#pragma once

#include "CoreMinimal.h"
#include "Components/Border.h"
#include "Components/Widget.h"
#include "Input/Events.h"

#include "Border_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "UBorder"))
class ANGELSCRIPTMANUALBINDCORE_API UBorder_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(ScriptCallable)
	static void BindOnMouseButtonDownEvent(UBorder* Object, UObject* InObject, 
	const FName& InFunctionName)
	{
		 Object->OnMouseButtonDownEvent.BindUFunction(InObject, InFunctionName);
	}

	UFUNCTION(ScriptCallable)
	static void UnbindOnMouseButtonDownEvent(UBorder* Object)
	{
		Object->OnMouseButtonDownEvent.Clear();
	}

	UFUNCTION(ScriptCallable)
	static void BindOnMouseButtonUpEvent(UBorder* Object, UObject* InObject, 
	const FName& InFunctionName)
	{
		Object->OnMouseButtonUpEvent.BindUFunction(InObject, InFunctionName);
	}

	UFUNCTION(ScriptCallable)
	static void UnbindOnMouseButtonUpEvent(UBorder* Object)
	{
		Object->OnMouseButtonUpEvent.Clear();
	}

	UFUNCTION(ScriptCallable)
	static void BindOnMouseMoveEvent(UBorder* Object, UObject* InObject, 
	const FName& InFunctionName)
	{
		Object->OnMouseMoveEvent.BindUFunction(InObject, InFunctionName);
	}

	UFUNCTION(ScriptCallable)
	static void UnbindOnMouseMoveEvent(UBorder* Object)
	{
		Object->OnMouseMoveEvent.Clear();
	}

	UFUNCTION(ScriptCallable)
	static void BindOnMouseDoubleClickEvent(UBorder* Object, UObject* InObject, 
	const FName& InFunctionName)
	{
		Object->OnMouseDoubleClickEvent.BindUFunction(InObject, InFunctionName);
	}

	UFUNCTION(ScriptCallable)
	static void UnbindOnMouseDoubleClickEvent(UBorder* Object)
	{
		Object->OnMouseDoubleClickEvent.Clear();
	}
};
