// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

// This is the only Foundation translation-unit header allowed to include
// vendored Angelscript SDK internals. Keep all version and layout assumptions
// in this one gate so an SDK update fails closed at compile time.
#if ANGELSCRIPT_AUTOBIND_RUNTIME_QUIESCENCE
#include "AngelscriptExecutionQuiescence.h"
#endif

#include "StartAngelscriptHeaders.h"
#include "angelscript.h"
#include "as_objecttype.h"
#include "as_scriptfunction.h"
#include "as_context.h"
#include "as_callfunc.h"
#include "EndAngelscriptHeaders.h"

#include <cstddef>

namespace AngelscriptAutoBind::Foundation::SDK
{
	using FObjectType = AS_NAMESPACE_QUALIFIER asCObjectType;
	using FScriptFunction = AS_NAMESPACE_QUALIFIER asCScriptFunction;
	using EFirstParamMetaData = AS_NAMESPACE_QUALIFIER asEFirstParamMetaData;

	static_assert(ANGELSCRIPT_VERSION == 23300,
		"AngelscriptManualBindCoreFoundation requires the locked Angelscript SDK version");
	static_assert(sizeof(FObjectType) == 728,
		"AngelscriptManualBindCoreFoundation requires the locked asCObjectType size");
	static_assert(alignof(FObjectType) == 8,
		"AngelscriptManualBindCoreFoundation requires the locked asCObjectType alignment");
	static_assert(offsetof(FObjectType, plainUserData) == 96,
		"AngelscriptManualBindCoreFoundation requires the locked plainUserData offset");
	static_assert(offsetof(FObjectType, derivedFrom) == 464,
		"AngelscriptManualBindCoreFoundation requires the locked derivedFrom offset");
	static_assert(offsetof(FObjectType, shadowType) == 504,
		"AngelscriptManualBindCoreFoundation requires the locked shadowType offset");
	static_assert(offsetof(FObjectType, templateBaseType) == 512,
		"AngelscriptManualBindCoreFoundation requires the locked templateBaseType offset");
}
