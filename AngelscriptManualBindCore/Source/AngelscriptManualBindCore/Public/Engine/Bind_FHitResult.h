// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// keep-as-is: a single shared empty hit result, bound into the FHitResult
// namespace as a global constant (see Bind_FHitResult.cpp). Only included by
// that one translation unit, so the static has exactly one instance.
#pragma once

#include "Engine/HitResult.h"

static const FHitResult EmptyHitResult{};
