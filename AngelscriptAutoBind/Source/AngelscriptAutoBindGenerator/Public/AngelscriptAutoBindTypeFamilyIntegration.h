// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptAutoBindGenerator.h"
#include "AngelscriptAutoBindTypeFamily.h"

class UStruct;

namespace AngelscriptAutoBind
{
	/** An explicit, fail-closed mapping from C++ identity to its module owner. */
	struct ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindTypeOwnerEntry
	{
		FString CanonicalName;
		FString Usr;
		FName OwnerModule;
		bool bDefinitionKnown = false;
		bool bDefinition = false;
		bool bConflict = false;
	};

	enum class EAutoBindOwnerResolution : uint8
	{
		Resolved,
		UnknownType,
		Conflict,
		Unresolved
	};

	/**
	 * Owner information is supplied by the caller.  The integration never
	 * derives an owner from a filesystem path or from a target-module hint.
	 */
	class ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindTypeOwnerRegistry final
	{
	public:
		bool Register(const FAutoBindTypeOwnerEntry& Entry, TArray<FString>* OutDiagnostics = nullptr);
		bool Resolve(
			const FString& CanonicalName,
			const FString& Usr,
			FAutoBindTypeOwnerEntry& OutEntry,
			EAutoBindOwnerResolution& OutResolution,
			TArray<FString>* OutDiagnostics = nullptr) const;
		const TArray<FAutoBindTypeOwnerEntry>& GetEntries() const { return Entries; }

	private:
		TArray<FAutoBindTypeOwnerEntry> Entries;
	};

	struct ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindTypeFamilyBuildReport
	{
		bool bSuccess = false;
		/** True only for a malformed frontend, owner/facet/edge conflict, cycle, or invalid graph. */
		bool bFatal = false;
		FAutoBindTypeFamilyGraph Graph;
		TArray<FString> Diagnostics;
		TArray<FString> FatalDiagnostics;
		struct FRejectedRelation
		{
			FString DerivedCanonicalName;
			FString DerivedUsr;
			FString BaseCanonicalName;
			FString BaseUsr;
			EAutoBindFamilyReason Reason = EAutoBindFamilyReason::UnknownType;
			FString ReasonDetail;
		};
		TArray<FRejectedRelation> RejectedRelations;
	};

	/** One legal direct conversion declaration and its declaration dependency. */
	struct ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindConversionItem
	{
		FAutoBindTypeToken Derived;
		FAutoBindTypeToken Base;
		FName DerivedShardOwner;
		FName BaseDeclarationDependency;
	};

	struct ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindConversionPlan
	{
		TArray<FAutoBindConversionItem> Items;
		TArray<FString> Diagnostics;
		TArray<FAutoBindTypeFamilyBuildReport::FRejectedRelation> RejectedRelations;
	};

	enum class EAutoBindRelationRuleKind : uint8
	{
		Exact,
		Subtree
	};

	struct ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindRelationRule
	{
		FAutoBindTypeToken Type;
		EAutoBindRelationRuleKind Kind = EAutoBindRelationRuleKind::Exact;
		bool bAllow = false;
	};

	struct ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindRelationClassification
	{
		FAutoBindFamilyDecision TopologyDecision;
		FAutoBindFamilyDecision ConversionDecision;
		EAutoBindFamilyReason DirectEdgeReason = EAutoBindFamilyReason::NotDerived;
		bool bHasDirectEdge = false;
		EAutoBindFamilyAccess Access = EAutoBindFamilyAccess::Unknown;
		bool bVirtual = false;
		bool bMultipleInheritance = false;
		bool bTemplateDependent = false;
		bool bUnresolved = false;
		bool bConflict = false;
		bool bSlicingRisk = false;
		bool bIncomplete = false;
	};

	/**
	 * P2b integration boundary.  It accepts only an explicit reflection list,
	 * header documents and an explicit owner registry; it performs no global
	 * object scan and has no P4 dynamic/carrier/interposer behavior.
	 */
	class ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindTypeFamilyIntegration final
	{
	public:
		static FAutoBindTypeFamilyBuildReport Build(
			const TArray<UStruct*>& ReflectedTypes,
			const TArray<FHeaderFrontendResult>& HeaderResults,
			FAutoBindTypeOwnerRegistry& OwnerRegistry);

		static FAutoBindConversionPlan MakeConversionPlan(
			const FAutoBindTypeFamilyGraph& Graph);

		/** Default deny; any matching deny wins independently of rule order. */
		static bool EvaluateRules(
			const FAutoBindTypeFamilyGraph& Graph,
			const TArray<FAutoBindRelationRule>& Rules,
			const FAutoBindTypeToken& Candidate,
			bool bTargetModuleEnabled = true,
			TArray<FString>* OutDiagnostics = nullptr);

		static FAutoBindRelationClassification Classify(
			const FAutoBindTypeFamilyGraph& Graph,
			const FAutoBindTypeToken& Derived,
			const FAutoBindTypeToken& Base);
	};
}
