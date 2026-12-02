// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptAutoBindTypeMetadata.h"

namespace AngelscriptAutoBind
{
	bool IsValidAutoBindFamilyTokenValue(const FString& Value)
	{
		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT("|"), false);
		if (Parts.Num() != 3 || Parts[0] != TEXT("ASAB.FamilyToken.v1")
			|| !Parts[1].StartsWith(TEXT("module=")) || !Parts[2].StartsWith(TEXT("root=")))
		{
			return false;
		}
		const FString Module = Parts[1].RightChop(7);
		const FString Root = Parts[2].RightChop(5);
		if (Module.IsEmpty() || Root.IsEmpty()) return false;
		for (const FString& Part : { Module, Root })
		{
			if (Part.TrimStartAndEnd() != Part) return false;
			for (const TCHAR Character : Part)
			{
				if (FChar::IsWhitespace(Character) || FChar::IsControl(Character)
					|| Character == TEXT('|') || Character == TEXT('=')) return false;
			}
		}
		return true;
	}

	bool FAutoBindFamilyToken::IsValid() const
	{
		return IsValidAutoBindFamilyTokenValue(Value);
	}

	FAutoBindFamilyToken MakeAutoBindFamilyToken(FName TargetModule, const FString& CanonicalRootCppQualifiedName)
	{
		FAutoBindFamilyToken Token;
		if (TargetModule.IsNone() || CanonicalRootCppQualifiedName.IsEmpty()
			|| CanonicalRootCppQualifiedName.TrimStartAndEnd() != CanonicalRootCppQualifiedName
			|| CanonicalRootCppQualifiedName.Contains(TEXT("|"))
			|| CanonicalRootCppQualifiedName.Contains(TEXT("="))
			|| CanonicalRootCppQualifiedName.Contains(TEXT("\n"))
			|| CanonicalRootCppQualifiedName.Contains(TEXT("\r"))
			|| CanonicalRootCppQualifiedName.Contains(TEXT("\t"))) return Token;
		Token.Value = FString::Printf(TEXT("ASAB.FamilyToken.v1|module=%s|root=%s"),
			*TargetModule.ToString(), *CanonicalRootCppQualifiedName);
		if (!Token.IsValid()) Token.Value.Reset();
		return Token;
	}

	bool FAutoBindTagIdentity::IsValid() const
	{
		return Serial > 0 && FamilyToken.IsValid() && Epoch > 0
			&& (DynamicToken.Value.IsEmpty() || DynamicToken.IsValid())
			&& static_cast<uint8>(Knownness) <= static_cast<uint8>(EAutoBindDynamicKnownness::ExactFactory)
			&& (Knownness == EAutoBindDynamicKnownness::Unknown) == DynamicToken.Value.IsEmpty();
	}

	bool IsValidAutoBindTypeTokenValue(const FString& Value)
	{
		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT("|"), false);
		if (Parts.Num() != 4 || Parts[0] != TEXT("ASAB.TypeToken.v1")
			|| !Parts[1].StartsWith(TEXT("kind="))
			|| !Parts[2].StartsWith(TEXT("module="))
			|| !Parts[3].StartsWith(TEXT("cpp=")))
		{
			return false;
		}

		const FString Kind = Parts[1].RightChop(5);
		const FString Module = Parts[2].RightChop(7);
		const FString CppName = Parts[3].RightChop(4);
		if ((Kind != TEXT("1") && Kind != TEXT("2")) || Module.IsEmpty() || CppName.IsEmpty())
		{
			return false;
		}
		for (const FString& Part : { Module, CppName })
		{
			if (Part.TrimStartAndEnd() != Part)
			{
				return false;
			}
			for (const TCHAR Character : Part)
			{
				if (FChar::IsWhitespace(Character) || FChar::IsControl(Character)
					|| Character == TEXT('|') || Character == TEXT('='))
				{
					return false;
				}
			}
		}
		return true;
	}

	EAutoBindStructKind GetAutoBindTypeTokenKind(const FAutoBindTypeToken& Token)
	{
		if (!Token.IsValid()) return EAutoBindStructKind::Unknown;
		TArray<FString> Parts;
		Token.Value.ParseIntoArray(Parts, TEXT("|"), false);
		if (Parts.Num() != 4) return EAutoBindStructKind::Unknown;
		const FString Kind = Parts[1].RightChop(5);
		return Kind == TEXT("1") ? EAutoBindStructKind::Value
			: Kind == TEXT("2") ? EAutoBindStructKind::Object : EAutoBindStructKind::Unknown;
	}

	EAutoBindDynamicKnownness PreferAutoBindDynamicKnownness(EAutoBindDynamicKnownness Left, EAutoBindDynamicKnownness Right)
	{
		return static_cast<uint8>(Left) >= static_cast<uint8>(Right) ? Left : Right;
	}

	FAutoBindTypeToken MakeAutoBindTypeToken(EAutoBindStructKind Kind, FName TargetModule, const FString& CanonicalCppQualifiedName)
	{
		FAutoBindTypeToken Token;
		if (TargetModule.IsNone() || CanonicalCppQualifiedName.IsEmpty() || Kind == EAutoBindStructKind::Unknown
			|| CanonicalCppQualifiedName.TrimStartAndEnd() != CanonicalCppQualifiedName
			|| CanonicalCppQualifiedName.Contains(TEXT("\n"))
			|| CanonicalCppQualifiedName.Contains(TEXT("\r"))
			|| CanonicalCppQualifiedName.Contains(TEXT("\t"))
			|| CanonicalCppQualifiedName.Contains(TEXT("|"))
			|| CanonicalCppQualifiedName.Contains(TEXT("=")))
		{
			return Token;
		}
		Token.Value = FString::Printf(TEXT("ASAB.TypeToken.v1|kind=%u|module=%s|cpp=%s"),
			static_cast<uint32>(Kind), *TargetModule.ToString(), *CanonicalCppQualifiedName);
		if (!Token.IsValid())
		{
			Token.Value.Reset();
		}
		return Token;
	}

	FAutoBindDynamicTagRecord MakeAutoBindDynamicTagRecord(const FAutoBindTypeToken& StaticToken, const FAutoBindTypeToken& DynamicToken, EAutoBindDynamicKnownness Evidence, FString Provenance)
	{
		FAutoBindDynamicTagRecord Record;
		Record.StaticToken = StaticToken;
		Record.DynamicToken = DynamicToken;
		// Evidence without both stable identities is not actionable.  This keeps
		// the concrete-family seam fail-closed while retaining the precedence
		// order for callers that merge multiple valid observations.
		const bool bValidEvidence = Evidence == EAutoBindDynamicKnownness::Unknown
			|| Evidence == EAutoBindDynamicKnownness::PropagatedKnown
			|| Evidence == EAutoBindDynamicKnownness::FreshOwnRTTI
			|| Evidence == EAutoBindDynamicKnownness::ExactFactory;
		Record.Knownness = Evidence == EAutoBindDynamicKnownness::Unknown
			? EAutoBindDynamicKnownness::Unknown
			: (StaticToken.IsValid() && DynamicToken.IsValid() && bValidEvidence
				? Evidence : EAutoBindDynamicKnownness::Unknown);
		if (Record.Knownness == EAutoBindDynamicKnownness::Unknown)
		{
			Record.DynamicToken = FAutoBindTypeToken{};
		}
		Record.Provenance = MoveTemp(Provenance);
		return Record;
	}
}
