// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Shared POD pointer holders extracted verbatim from Bind_FProperty.cpp so the
// legacy helper face (batch B2b, GetDataPtr) can return FDataPtr without
// duplicating the type. The Bind_FProperty face still owns the AS registration
// and script surface of both types.
#pragma once

#include "CoreMinimal.h"

class FProperty;

/**
 * Local POD replacement for the original project USTRUCT FDataPtr. The Bind_FProperty face
 * owns the AS registration and script surface (ToString/IsValid/opEquals/
 * opNotEquals plus FDataPtr::Create); legacy helper only returns it.
 */
struct FDataPtr
{
	void* DataPtr = nullptr;

	FDataPtr() = default;
	explicit FDataPtr(void* Data) : DataPtr(Data) {}

	bool operator==(const FDataPtr& Other) const { return DataPtr == Other.DataPtr; }
	bool operator!=(const FDataPtr& Other) const { return DataPtr != Other.DataPtr; }

	FString ToString() const
	{
		// %p shows the pointer address.
		return FString::Printf(TEXT("%p"), static_cast<const void*>(DataPtr));
	}

	bool IsValid() const { return DataPtr != nullptr; }

	void* GetDataPtr() const { return DataPtr; }

	static FDataPtr Create(void* Data, int)
	{
		return FDataPtr(Data);
	}
};

/**
 * Local POD replacement for the original project `using FPropertyPtr = TRawPtr<FProperty>`
 * alias: a plain FProperty address holder that scripts can store in TArray.
 * Not lease-backed; the deferred ToTRawPtr() mints a Foundation view on demand.
 */
struct FPropertyPtr
{
	FProperty* RawPtr = nullptr;

	bool operator==(const FPropertyPtr& Other) const { return RawPtr == Other.RawPtr; }
	bool operator!=(const FPropertyPtr& Other) const { return RawPtr != Other.RawPtr; }

	bool IsValid() const { return RawPtr != nullptr; }
	void Reset() { RawPtr = nullptr; }

	FDataPtr ToDataPtr() const { return FDataPtr(RawPtr); }

	FString ToString() const
	{
		return FString::Printf(TEXT("%p"), static_cast<const void*>(RawPtr));
	}
};
