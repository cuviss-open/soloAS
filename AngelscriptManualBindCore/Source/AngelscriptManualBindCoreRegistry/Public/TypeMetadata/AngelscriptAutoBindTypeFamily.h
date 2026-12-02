// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptAutoBindTypeMetadata.h"

namespace AngelscriptAutoBind
{
	/** The collector that contributed a type-family fact. */
	enum class EAutoBindFamilySource : uint8
	{
		None = 0,
		Reflection = 1 << 0,
		Header = 1 << 1,
		Both = 3
	};

	FORCEINLINE EAutoBindFamilySource operator|(EAutoBindFamilySource Left, EAutoBindFamilySource Right)
	{
		return static_cast<EAutoBindFamilySource>(static_cast<uint8>(Left) | static_cast<uint8>(Right));
	}

	FORCEINLINE bool HasAutoBindFamilySource(EAutoBindFamilySource Sources, EAutoBindFamilySource Source)
	{
		return (static_cast<uint8>(Sources) & static_cast<uint8>(Source)) != 0;
	}

	enum class EAutoBindFamilyAccess : uint8
	{
		Unknown,
		Public,
		Protected,
		Private
	};

	/** Stable reason codes are deliberately independent of display text. */
	enum class EAutoBindFamilyReason : uint8
	{
		None,
		InvalidToken,
		UnknownType,
		Unresolved,
		Inaccessible,
		VirtualBase,
		TemplateDependent,
		MultipleInheritance,
		Ambiguous,
		ConflictingSources,
		Cycle,
		SlicingRisk,
		NotDerived,
		DynamicEvidenceRequired,
		IncompleteFacts,
		InvalidGraph
	};

	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindTypeFamilyNode
	{
		FAutoBindTypeToken Token;
		EAutoBindFamilySource Sources = EAutoBindFamilySource::None;
		bool bReflectionFacet = false;
		bool bHeaderFacet = false;
		bool bHeaderVirtual = false;
		bool bSlicingRisk = false;
		bool bHeaderVirtualScanComplete = false;
		bool bHeaderSlicingRiskKnown = false;
		bool bConflict = false;
		EAutoBindFamilyReason Reason = EAutoBindFamilyReason::None;
	};

	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindTypeFamilyEdge
	{
		FAutoBindTypeToken Derived;
		FAutoBindTypeToken Base;
		EAutoBindFamilySource Source = EAutoBindFamilySource::None;
		/** Cross-module ownership is always the derived shard/module. */
		FName DerivedOwnerModule;
		EAutoBindFamilyAccess Access = EAutoBindFamilyAccess::Unknown;
		bool bAccessKnown = false;
		bool bVirtual = false;
		bool bVirtualKnown = false;
		bool bResolved = true;
		bool bResolvedKnown = false;
		bool bTemplateDependent = false;
		bool bTemplateDependentKnown = false;
		bool bMultipleInheritance = false;
		bool bMultipleInheritanceKnown = false;
		bool bAmbiguous = false;
		bool bAmbiguousKnown = false;
		bool bSlicingRisk = false;
		bool bSlicingRiskKnown = false;
		bool bConflict = false;
		EAutoBindFamilyReason Reason = EAutoBindFamilyReason::None;
		FString ReasonDetail;

		bool IsCandidate() const;
		bool IsValidIdentity() const;
	};

	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindFamilyDecision
	{
		bool bAllowed = false;
		/** True when the pair is a confirmed static topology relation, even if
		 * conversion is denied by access, virtual-base or slicing rules. */
		bool bTopology = false;
		EAutoBindFamilyReason Reason = EAutoBindFamilyReason::None;
		EAutoBindFamilySource Sources = EAutoBindFamilySource::None;
		/** Saturated path counts: 0, 1, or 2 (2 means two-or-more). */
		uint8 TopologyPathCount = 0;
		uint8 LegalPathCount = 0;
		FString ReasonDetail;
	};

	/**
	 * Frozen, read-only static metadata.  All consumers use this object; none
	 * is allowed to re-interpret reflection/header provenance independently.
	 */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindTypeFamilyGraph final
	{
	public:
		bool IsFrozen() const { return bFrozen; }
		bool IsValid() const { return bFrozen && bValid; }
		const TArray<FAutoBindTypeFamilyNode>& GetNodes() const { return Nodes; }
		const TArray<FAutoBindTypeFamilyEdge>& GetEdges() const { return Edges; }

		const FAutoBindTypeFamilyNode* FindNode(const FAutoBindTypeToken& Token) const;
		bool GetAutoBindDirectBaseTypes(const FAutoBindTypeToken& Derived, TArray<FAutoBindTypeToken>& OutBases) const;
		bool GetAutoBindBaseType(const FAutoBindTypeToken& Derived, FAutoBindTypeToken& OutBase) const;
		FAutoBindTypeToken GetAutoBindBaseType(const FAutoBindTypeToken& Derived) const;
		bool IsAutoBindDerivedFrom(const FAutoBindTypeToken& Derived, const FAutoBindTypeToken& Base) const;

		/** Shared decisions for generated conversion registration, :* rules and classifiers. */
		FAutoBindFamilyDecision EvaluateConversion(const FAutoBindTypeToken& Derived, const FAutoBindTypeToken& Base) const;
		FAutoBindFamilyDecision EvaluateSubtreeRelation(const FAutoBindTypeToken& Derived, const FAutoBindTypeToken& Base) const;
		FAutoBindFamilyDecision ClassifyRelation(const FAutoBindTypeToken& Derived, const FAutoBindTypeToken& Base) const;
		const FAutoBindFamilyDecision& GetInvalidGraphDecision() const { return InvalidGraphDecision; }

	private:
		friend class FAutoBindTypeFamilyGraphBuilder;
		bool bFrozen = false;
		bool bValid = false;
		TArray<FAutoBindTypeFamilyNode> Nodes;
		TArray<FAutoBindTypeFamilyEdge> Edges;
		TMap<FString, int32> NodeIndices;
		TMap<FString, TSet<FString>> Closure;
		TMap<FString, TSet<FString>> TopologyClosure;
		TMap<FString, FAutoBindFamilyDecision> PairDecisions;
		FAutoBindFamilyDecision InvalidGraphDecision;
	};

	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindTypeFamilyGraphBuilder final
	{
	public:
		void Reset();
		void AddNode(const FAutoBindTypeFamilyNode& Node);
		void AddEdge(const FAutoBindTypeFamilyEdge& Edge);
		bool Freeze(FAutoBindTypeFamilyGraph& OutGraph, TArray<FString>* OutDiagnostics = nullptr) const;

	private:
		TArray<FAutoBindTypeFamilyNode> InputNodes;
		TArray<FAutoBindTypeFamilyEdge> InputEdges;
	};

	ANGELSCRIPTMANUALBINDCOREREGISTRY_API const TCHAR* LexAutoBindFamilyReason(EAutoBindFamilyReason Reason);
}
