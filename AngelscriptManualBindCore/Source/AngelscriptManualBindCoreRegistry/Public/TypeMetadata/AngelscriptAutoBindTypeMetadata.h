// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

namespace AngelscriptAutoBind
{
	enum class EAutoBindStructKind : uint8
	{
		Unknown = 0,
		Value = 1,
		Object = 2
	};

	/** Validates the complete, delimiter-stable v1 token representation. */
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool IsValidAutoBindTypeTokenValue(const FString& Value);
	struct FAutoBindTypeToken
	{
		FString Value;
		bool IsValid() const { return IsValidAutoBindTypeTokenValue(Value); }
		bool operator==(const FAutoBindTypeToken& Other) const { return Value == Other.Value; }
		bool operator!=(const FAutoBindTypeToken& Other) const { return !(*this == Other); }
	};

	/** Stable identity for a struct family.  It deliberately contains no address. */
	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindFamilyToken
	{
		FString Value;
		bool IsValid() const;
		bool operator==(const FAutoBindFamilyToken& Other) const { return Value == Other.Value; }
		bool operator!=(const FAutoBindFamilyToken& Other) const { return !(*this == Other); }
	};

	ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool IsValidAutoBindFamilyTokenValue(const FString& Value);
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindFamilyToken MakeAutoBindFamilyToken(
		FName TargetModule,
		const FString& CanonicalRootCppQualifiedName);

	enum class EAutoBindDynamicKnownness : uint8
	{
		Unknown,
		PropagatedKnown,
		FreshOwnRTTI,
		ExactFactory
	};

	/** Identity physically attached to a wrapper. Serial is monotonic, never an address. */
	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindTagIdentity
	{
		uint64 Serial = 0;
		FAutoBindFamilyToken FamilyToken;
		FAutoBindTypeToken DynamicToken;
		uint64 Epoch = 0;
		EAutoBindDynamicKnownness Knownness = EAutoBindDynamicKnownness::Unknown;

		bool IsValid() const;
	};

	ANGELSCRIPTMANUALBINDCOREREGISTRY_API EAutoBindStructKind GetAutoBindTypeTokenKind(const FAutoBindTypeToken& Token);

	struct FAutoBindDynamicTagRecord
	{
		FAutoBindTypeToken StaticToken;
		FAutoBindTypeToken DynamicToken;
		EAutoBindDynamicKnownness Knownness = EAutoBindDynamicKnownness::Unknown;
		FString Provenance;
	};

	/** Returns the stronger evidence according to the stable knownness order. */
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API EAutoBindDynamicKnownness PreferAutoBindDynamicKnownness(
		EAutoBindDynamicKnownness Left,
		EAutoBindDynamicKnownness Right);

	ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindTypeToken MakeAutoBindTypeToken(
		EAutoBindStructKind Kind,
		FName TargetModule,
		const FString& CanonicalCppQualifiedName);

	ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindDynamicTagRecord MakeAutoBindDynamicTagRecord(
		const FAutoBindTypeToken& StaticToken,
		const FAutoBindTypeToken& DynamicToken,
		EAutoBindDynamicKnownness Evidence,
		FString Provenance);
}
