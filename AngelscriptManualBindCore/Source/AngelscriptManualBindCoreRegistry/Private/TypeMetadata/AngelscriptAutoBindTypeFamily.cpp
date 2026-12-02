// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptAutoBindTypeFamily.h"

namespace AngelscriptAutoBind
{
namespace
{
struct FSourceFacts
{
	bool bSeen = false; EAutoBindFamilyAccess Access = EAutoBindFamilyAccess::Unknown; bool bAccessKnown = false;
	bool bVirtual = false; bool bVirtualKnown = false; bool bResolved = true; bool bResolvedKnown = false;
	bool bTemplateDependent = false; bool bTemplateDependentKnown = false; bool bMultipleInheritance = false; bool bMultipleInheritanceKnown = false;
	bool bAmbiguous = false; bool bAmbiguousKnown = false; bool bSlicingRisk = false; bool bSlicingRiskKnown = false;
	EAutoBindFamilyReason Reason = EAutoBindFamilyReason::None;
};
struct FAccumulator { FAutoBindTypeToken Derived; FAutoBindTypeToken Base; FSourceFacts Reflection; FSourceFacts Header; bool bConflict = false; };
FString EdgeKey(const FAutoBindTypeToken& D, const FAutoBindTypeToken& B) { return FString::Printf(TEXT("%s\x1f%s"), *D.Value, *B.Value); }
void Diagnostic(TArray<FString>* Out, const TCHAR* Text) { if (Out) Out->Add(Text); }
int32 ReasonPriority(EAutoBindFamilyReason R)
{
	switch (R) { case EAutoBindFamilyReason::InvalidGraph: return 100; case EAutoBindFamilyReason::ConflictingSources: return 95; case EAutoBindFamilyReason::Ambiguous: return 90; case EAutoBindFamilyReason::InvalidToken: return 85; case EAutoBindFamilyReason::Cycle: return 80; case EAutoBindFamilyReason::Unresolved: return 70; case EAutoBindFamilyReason::TemplateDependent: return 65; case EAutoBindFamilyReason::IncompleteFacts: return 60; case EAutoBindFamilyReason::VirtualBase: return 50; case EAutoBindFamilyReason::MultipleInheritance: return 45; case EAutoBindFamilyReason::SlicingRisk: return 40; case EAutoBindFamilyReason::Inaccessible: return 30; default: return 0; }
}
EAutoBindFamilyReason MergeReason(EAutoBindFamilyReason A, EAutoBindFamilyReason B)
{
	if (A == EAutoBindFamilyReason::None) return B;
	if (B == EAutoBindFamilyReason::None) return A;
	return ReasonPriority(B) > ReasonPriority(A) ? B : A;
}
bool FactsConflict(const FSourceFacts& A, const FSourceFacts& B)
{
	return (A.bAccessKnown && B.bAccessKnown && A.Access != B.Access) || (A.bVirtualKnown && B.bVirtualKnown && A.bVirtual != B.bVirtual)
		|| (A.bResolvedKnown && B.bResolvedKnown && A.bResolved != B.bResolved) || (A.bTemplateDependentKnown && B.bTemplateDependentKnown && A.bTemplateDependent != B.bTemplateDependent)
		|| (A.bMultipleInheritanceKnown && B.bMultipleInheritanceKnown && A.bMultipleInheritance != B.bMultipleInheritance)
		|| (A.bAmbiguousKnown && B.bAmbiguousKnown && A.bAmbiguous != B.bAmbiguous) || (A.bSlicingRiskKnown && B.bSlicingRiskKnown && A.bSlicingRisk != B.bSlicingRisk)
		|| (A.Reason != EAutoBindFamilyReason::None && B.Reason != EAutoBindFamilyReason::None && A.Reason != B.Reason);
}
void MergeFacts(FSourceFacts& D, const FAutoBindTypeFamilyEdge& E, bool& Conflict)
{
	// Explicit conflict is part of the input evidence and must survive merge.
	Conflict |= E.bConflict;
	FSourceFacts I; I.bSeen = true; I.Access = E.Access; I.bAccessKnown = E.bAccessKnown; I.bVirtual = E.bVirtual; I.bVirtualKnown = E.bVirtualKnown;
	I.bResolved = E.bResolved; I.bResolvedKnown = E.bResolvedKnown; I.bTemplateDependent = E.bTemplateDependent; I.bTemplateDependentKnown = E.bTemplateDependentKnown;
	I.bMultipleInheritance = E.bMultipleInheritance; I.bMultipleInheritanceKnown = E.bMultipleInheritanceKnown; I.bAmbiguous = E.bAmbiguous; I.bAmbiguousKnown = E.bAmbiguousKnown;
	I.bSlicingRisk = E.bSlicingRisk; I.bSlicingRiskKnown = E.bSlicingRiskKnown; I.Reason = E.Reason;
	if (D.bSeen && FactsConflict(D, I)) Conflict = true;
	if (!D.bSeen) { D = I; return; }
	if (!D.bAccessKnown && I.bAccessKnown) D.Access = I.Access; if (!D.bVirtualKnown && I.bVirtualKnown) D.bVirtual = I.bVirtual;
	if (!D.bResolvedKnown && I.bResolvedKnown) D.bResolved = I.bResolved; if (!D.bTemplateDependentKnown && I.bTemplateDependentKnown) D.bTemplateDependent = I.bTemplateDependent;
	if (!D.bMultipleInheritanceKnown && I.bMultipleInheritanceKnown) D.bMultipleInheritance = I.bMultipleInheritance; if (!D.bAmbiguousKnown && I.bAmbiguousKnown) D.bAmbiguous = I.bAmbiguous;
	if (!D.bSlicingRiskKnown && I.bSlicingRiskKnown) D.bSlicingRisk = I.bSlicingRisk;
	D.bAccessKnown |= I.bAccessKnown; D.bVirtualKnown |= I.bVirtualKnown; D.bResolvedKnown |= I.bResolvedKnown; D.bTemplateDependentKnown |= I.bTemplateDependentKnown;
	D.bMultipleInheritanceKnown |= I.bMultipleInheritanceKnown; D.bAmbiguousKnown |= I.bAmbiguousKnown; D.bSlicingRiskKnown |= I.bSlicingRiskKnown;
	D.Reason = MergeReason(D.Reason, I.Reason);
}
EAutoBindFamilyReason StableEdgeReason(const FAutoBindTypeFamilyEdge& E)
{
	if (!E.IsValidIdentity()) return EAutoBindFamilyReason::InvalidToken; if (E.bConflict) return EAutoBindFamilyReason::ConflictingSources;
	if (!E.bAccessKnown || !E.bVirtualKnown || !E.bResolvedKnown || !E.bTemplateDependentKnown || !E.bMultipleInheritanceKnown || !E.bAmbiguousKnown || !E.bSlicingRiskKnown) return EAutoBindFamilyReason::IncompleteFacts;
	if (E.Reason != EAutoBindFamilyReason::None) return E.Reason;
	if (!E.bResolved) return EAutoBindFamilyReason::Unresolved; if (E.bTemplateDependent) return EAutoBindFamilyReason::TemplateDependent;
	if (E.Access != EAutoBindFamilyAccess::Public) return EAutoBindFamilyReason::Inaccessible; if (E.bAmbiguous) return EAutoBindFamilyReason::Ambiguous;
	if (E.bVirtual) return EAutoBindFamilyReason::VirtualBase; if (E.bMultipleInheritance) return EAutoBindFamilyReason::MultipleInheritance;
	if (E.bSlicingRisk) return EAutoBindFamilyReason::SlicingRisk; return EAutoBindFamilyReason::None;
}
bool HasCompleteHeaderFacts(const FAutoBindTypeFamilyNode* Node)
{
	return Node != nullptr && Node->bHeaderFacet && Node->bHeaderVirtualScanComplete && Node->bHeaderSlicingRiskKnown;
}
bool HasCompleteHeaderFacts(const FAutoBindTypeFamilyEdge& Edge, const FAutoBindTypeFamilyNode* Derived, const FAutoBindTypeFamilyNode* Base)
{
	return !HasAutoBindFamilySource(Edge.Source, EAutoBindFamilySource::Header) || (HasCompleteHeaderFacts(Derived) && HasCompleteHeaderFacts(Base));
}
bool IsTopologyReason(EAutoBindFamilyReason Reason)
{
	switch (Reason)
	{
	case EAutoBindFamilyReason::None:
	case EAutoBindFamilyReason::Inaccessible:
	case EAutoBindFamilyReason::VirtualBase:
	case EAutoBindFamilyReason::MultipleInheritance:
	case EAutoBindFamilyReason::Ambiguous:
	case EAutoBindFamilyReason::SlicingRisk:
		return true;
	default:
		return false;
	}
}
bool IsTopologyEdge(const FAutoBindTypeFamilyEdge& E)
{
	return E.IsValidIdentity() && !E.bConflict && E.bAccessKnown && E.bVirtualKnown && E.bResolvedKnown && E.bTemplateDependentKnown
		&& E.bMultipleInheritanceKnown && E.bAmbiguousKnown && E.bSlicingRiskKnown && E.bResolved && !E.bTemplateDependent && IsTopologyReason(E.Reason);
}
uint8 SaturatingAdd(uint8 A, uint8 B) { return static_cast<uint8>(FMath::Min(2, static_cast<int32>(A) + static_cast<int32>(B))); }
}

bool FAutoBindTypeFamilyEdge::IsValidIdentity() const { return Derived.IsValid() && Base.IsValid() && Source != EAutoBindFamilySource::None; }
bool FAutoBindTypeFamilyEdge::IsCandidate() const
{
	return IsValidIdentity() && !bConflict && bAccessKnown && bVirtualKnown && bResolvedKnown && bTemplateDependentKnown && bMultipleInheritanceKnown && bAmbiguousKnown && bSlicingRiskKnown
		&& Access == EAutoBindFamilyAccess::Public && bResolved && !bTemplateDependent && !bMultipleInheritance && !bAmbiguous && !bVirtual && !bSlicingRisk && Reason == EAutoBindFamilyReason::None;
}
const TCHAR* LexAutoBindFamilyReason(EAutoBindFamilyReason R)
{
	switch (R) { case EAutoBindFamilyReason::None: return TEXT("none"); case EAutoBindFamilyReason::InvalidToken: return TEXT("invalid-token"); case EAutoBindFamilyReason::UnknownType: return TEXT("unknown-type"); case EAutoBindFamilyReason::Unresolved: return TEXT("unresolved"); case EAutoBindFamilyReason::Inaccessible: return TEXT("inaccessible"); case EAutoBindFamilyReason::VirtualBase: return TEXT("virtual-base"); case EAutoBindFamilyReason::TemplateDependent: return TEXT("template-dependent"); case EAutoBindFamilyReason::MultipleInheritance: return TEXT("multiple-inheritance"); case EAutoBindFamilyReason::Ambiguous: return TEXT("ambiguous"); case EAutoBindFamilyReason::ConflictingSources: return TEXT("conflicting-sources"); case EAutoBindFamilyReason::Cycle: return TEXT("cycle"); case EAutoBindFamilyReason::SlicingRisk: return TEXT("slicing-risk"); case EAutoBindFamilyReason::NotDerived: return TEXT("not-derived"); case EAutoBindFamilyReason::DynamicEvidenceRequired: return TEXT("dynamic-evidence-required"); case EAutoBindFamilyReason::IncompleteFacts: return TEXT("incomplete-facts"); case EAutoBindFamilyReason::InvalidGraph: return TEXT("invalid-graph"); default: return TEXT("unknown-reason"); }
}
void FAutoBindTypeFamilyGraphBuilder::Reset() { InputNodes.Reset(); InputEdges.Reset(); }
void FAutoBindTypeFamilyGraphBuilder::AddNode(const FAutoBindTypeFamilyNode& N) { InputNodes.Add(N); }
void FAutoBindTypeFamilyGraphBuilder::AddEdge(const FAutoBindTypeFamilyEdge& E) { InputEdges.Add(E); }
const FAutoBindTypeFamilyNode* FAutoBindTypeFamilyGraph::FindNode(const FAutoBindTypeToken& T) const { const int32* I = NodeIndices.Find(T.Value); return I && Nodes.IsValidIndex(*I) ? &Nodes[*I] : nullptr; }

bool FAutoBindTypeFamilyGraph::GetAutoBindDirectBaseTypes(const FAutoBindTypeToken& D, TArray<FAutoBindTypeToken>& Out) const
{
	Out.Reset(); if (!IsValid() || FindNode(D) == nullptr) return false;
	for (const FAutoBindTypeFamilyEdge& E : Edges) if (E.Derived.Value == D.Value && FindNode(E.Base) != nullptr && IsTopologyEdge(E)) Out.Add(E.Base);
	Out.Sort([](const FAutoBindTypeToken& A, const FAutoBindTypeToken& B) { return A.Value < B.Value; }); return Out.Num() > 0;
}
bool FAutoBindTypeFamilyGraph::GetAutoBindBaseType(const FAutoBindTypeToken& D, FAutoBindTypeToken& Out) const { Out.Value.Reset(); TArray<FAutoBindTypeToken> Bases; if (!GetAutoBindDirectBaseTypes(D, Bases) || Bases.Num() != 1) return false; Out = Bases[0]; return true; }
FAutoBindTypeToken FAutoBindTypeFamilyGraph::GetAutoBindBaseType(const FAutoBindTypeToken& D) const { FAutoBindTypeToken R; GetAutoBindBaseType(D, R); return R; }
bool FAutoBindTypeFamilyGraph::IsAutoBindDerivedFrom(const FAutoBindTypeToken& D, const FAutoBindTypeToken& B) const
{
	if (!IsValid() || !D.IsValid() || !B.IsValid() || FindNode(D) == nullptr || FindNode(B) == nullptr) return false; if (D.Value == B.Value) return true;
	const TSet<FString>* Bases = TopologyClosure.Find(D.Value); return Bases && Bases->Contains(B.Value);
}
FAutoBindFamilyDecision FAutoBindTypeFamilyGraph::EvaluateConversion(const FAutoBindTypeToken& D, const FAutoBindTypeToken& B) const
{
	if (!IsValid()) return InvalidGraphDecision; if (!D.IsValid() || !B.IsValid() || FindNode(D) == nullptr || FindNode(B) == nullptr) { FAutoBindFamilyDecision R; R.Reason = EAutoBindFamilyReason::UnknownType; R.ReasonDetail = LexAutoBindFamilyReason(R.Reason); return R; }
	const FString Key = EdgeKey(D, B); if (const FAutoBindFamilyDecision* Existing = PairDecisions.Find(Key)) return *Existing;
	FAutoBindFamilyDecision R; if (D.Value == B.Value) { R.bAllowed = true; R.bTopology = true; R.TopologyPathCount = 1; R.LegalPathCount = 1; } else { R.Reason = EAutoBindFamilyReason::NotDerived; R.ReasonDetail = LexAutoBindFamilyReason(R.Reason); } return R;
}
FAutoBindFamilyDecision FAutoBindTypeFamilyGraph::EvaluateSubtreeRelation(const FAutoBindTypeToken& D, const FAutoBindTypeToken& B) const
{
	if (!IsValid()) return InvalidGraphDecision; FAutoBindFamilyDecision R = EvaluateConversion(D, B); if (R.bTopology) { R.bAllowed = true; R.Reason = EAutoBindFamilyReason::None; R.ReasonDetail = LexAutoBindFamilyReason(R.Reason); } return R;
}
FAutoBindFamilyDecision FAutoBindTypeFamilyGraph::ClassifyRelation(const FAutoBindTypeToken& D, const FAutoBindTypeToken& B) const { return EvaluateConversion(D, B); }

bool FAutoBindTypeFamilyGraphBuilder::Freeze(FAutoBindTypeFamilyGraph& OutGraph, TArray<FString>* OutDiagnostics) const
{
	OutGraph = FAutoBindTypeFamilyGraph(); TArray<FAutoBindTypeFamilyNode> Nodes = InputNodes; Nodes.Sort([](const FAutoBindTypeFamilyNode& A, const FAutoBindTypeFamilyNode& B) { return A.Token.Value < B.Token.Value; });
	TMap<FString, int32> NodeMap; TMap<FString, bool> HeaderVirtual; TMap<FString, bool> HeaderSlicing;
	for (const FAutoBindTypeFamilyNode& I : Nodes)
	{
		if (!I.Token.IsValid() || GetAutoBindTypeTokenKind(I.Token) != EAutoBindStructKind::Value) { Diagnostic(OutDiagnostics, TEXT("type-family node requires a valid value token")); return false; }
		if (const int32* Existing = NodeMap.Find(I.Token.Value))
		{
			FAutoBindTypeFamilyNode& N = OutGraph.Nodes[*Existing];
			if (I.bHeaderFacet && N.bHeaderFacet && I.bHeaderVirtualScanComplete && N.bHeaderVirtualScanComplete && (HeaderVirtual.FindRef(I.Token.Value) != I.bHeaderVirtual || HeaderSlicing.FindRef(I.Token.Value) != I.bSlicingRisk)) N.bConflict = true;
			N.bConflict |= I.bConflict; N.Sources = N.Sources | I.Sources; N.bReflectionFacet |= I.bReflectionFacet; N.bHeaderFacet |= I.bHeaderFacet; N.bHeaderVirtual |= I.bHeaderVirtual; N.bSlicingRisk |= I.bSlicingRisk; N.bHeaderVirtualScanComplete |= I.bHeaderVirtualScanComplete; N.bHeaderSlicingRiskKnown |= I.bHeaderSlicingRiskKnown; N.Reason = MergeReason(N.Reason, I.Reason);
		}
		else { const int32 Index = OutGraph.Nodes.Add(I); NodeMap.Add(I.Token.Value, Index); }
		if (I.bHeaderFacet && HeaderVirtual.Find(I.Token.Value) == nullptr) { HeaderVirtual.Add(I.Token.Value, I.bHeaderVirtual); HeaderSlicing.Add(I.Token.Value, I.bSlicingRisk); }
	}
	for (FAutoBindTypeFamilyNode& N : OutGraph.Nodes) if (N.bConflict) N.Reason = EAutoBindFamilyReason::ConflictingSources;

	TArray<FAutoBindTypeFamilyEdge> Edges = InputEdges;
	Edges.Sort([](const FAutoBindTypeFamilyEdge& A, const FAutoBindTypeFamilyEdge& B)
	{
		const FString L = EdgeKey(A.Derived, A.Base), R = EdgeKey(B.Derived, B.Base);
		if (L != R) return L < R;
		if (A.Source != B.Source) return static_cast<uint8>(A.Source) < static_cast<uint8>(B.Source);
		// MergeFacts keeps the first known value; impose a total order over all
		// facts so duplicate permutations produce identical frozen edges.
		auto LessBool = [](bool X, bool Y) { return static_cast<uint8>(X) < static_cast<uint8>(Y); };
		if (A.bConflict != B.bConflict) return LessBool(A.bConflict, B.bConflict);
		if (A.bAccessKnown != B.bAccessKnown) return LessBool(A.bAccessKnown, B.bAccessKnown);
		if (A.Access != B.Access) return static_cast<uint8>(A.Access) < static_cast<uint8>(B.Access);
		if (A.bVirtualKnown != B.bVirtualKnown) return LessBool(A.bVirtualKnown, B.bVirtualKnown);
		if (A.bVirtual != B.bVirtual) return LessBool(A.bVirtual, B.bVirtual);
		if (A.bResolvedKnown != B.bResolvedKnown) return LessBool(A.bResolvedKnown, B.bResolvedKnown);
		if (A.bResolved != B.bResolved) return LessBool(A.bResolved, B.bResolved);
		if (A.bTemplateDependentKnown != B.bTemplateDependentKnown) return LessBool(A.bTemplateDependentKnown, B.bTemplateDependentKnown);
		if (A.bTemplateDependent != B.bTemplateDependent) return LessBool(A.bTemplateDependent, B.bTemplateDependent);
		if (A.bMultipleInheritanceKnown != B.bMultipleInheritanceKnown) return LessBool(A.bMultipleInheritanceKnown, B.bMultipleInheritanceKnown);
		if (A.bMultipleInheritance != B.bMultipleInheritance) return LessBool(A.bMultipleInheritance, B.bMultipleInheritance);
		if (A.bAmbiguousKnown != B.bAmbiguousKnown) return LessBool(A.bAmbiguousKnown, B.bAmbiguousKnown);
		if (A.bAmbiguous != B.bAmbiguous) return LessBool(A.bAmbiguous, B.bAmbiguous);
		if (A.bSlicingRiskKnown != B.bSlicingRiskKnown) return LessBool(A.bSlicingRiskKnown, B.bSlicingRiskKnown);
		if (A.bSlicingRisk != B.bSlicingRisk) return LessBool(A.bSlicingRisk, B.bSlicingRisk);
		return static_cast<uint8>(A.Reason) < static_cast<uint8>(B.Reason);
	});
	TMap<FString, int32> EdgeMap; TArray<FAccumulator> Acc; TSet<FString> ExplicitReasonEdges;
	for (const FAutoBindTypeFamilyEdge& I : Edges)
	{
		if (!I.Derived.IsValid() || !I.Base.IsValid() || GetAutoBindTypeTokenKind(I.Derived) != EAutoBindStructKind::Value || GetAutoBindTypeTokenKind(I.Base) != EAutoBindStructKind::Value || I.Source == EAutoBindFamilySource::None) { Diagnostic(OutDiagnostics, TEXT("type-family edge requires value tokens and a source")); return false; }
		TArray<FString> Parts; I.Derived.Value.ParseIntoArray(Parts, TEXT("|"), false); const FName Owner = Parts.Num() == 4 ? FName(*Parts[2].RightChop(7)) : NAME_None; if (!I.DerivedOwnerModule.IsNone() && I.DerivedOwnerModule != Owner) { Diagnostic(OutDiagnostics, TEXT("type-family edge owner must be the derived module")); return false; }
		const FString Key = EdgeKey(I.Derived, I.Base); int32 Index = INDEX_NONE; if (const int32* Existing = EdgeMap.Find(Key)) Index = *Existing; else Index = EdgeMap.Add(Key, Acc.AddDefaulted()); FAccumulator& A = Acc[Index]; A.Derived = I.Derived; A.Base = I.Base; if (I.Reason != EAutoBindFamilyReason::None) ExplicitReasonEdges.Add(Key); if (HasAutoBindFamilySource(I.Source, EAutoBindFamilySource::Reflection)) MergeFacts(A.Reflection, I, A.bConflict); if (HasAutoBindFamilySource(I.Source, EAutoBindFamilySource::Header)) MergeFacts(A.Header, I, A.bConflict);
	}
	for (const FAccumulator& A : Acc)
	{
		FAutoBindTypeFamilyEdge E; E.Derived = A.Derived; E.Base = A.Base; TArray<FString> Parts; E.Derived.Value.ParseIntoArray(Parts, TEXT("|"), false); if (Parts.Num() == 4) E.DerivedOwnerModule = FName(*Parts[2].RightChop(7)); const FSourceFacts* P = A.Reflection.bSeen ? &A.Reflection : &A.Header; if (A.Reflection.bSeen) E.Source = E.Source | EAutoBindFamilySource::Reflection; if (A.Header.bSeen) E.Source = E.Source | EAutoBindFamilySource::Header;
		E.Access = P->Access; E.bAccessKnown = P->bAccessKnown; E.bVirtual = P->bVirtual; E.bVirtualKnown = P->bVirtualKnown; E.bResolved = P->bResolved; E.bResolvedKnown = P->bResolvedKnown; E.bTemplateDependent = P->bTemplateDependent; E.bTemplateDependentKnown = P->bTemplateDependentKnown; E.bMultipleInheritance = P->bMultipleInheritance; E.bMultipleInheritanceKnown = P->bMultipleInheritanceKnown; E.bAmbiguous = P->bAmbiguous; E.bAmbiguousKnown = P->bAmbiguousKnown; E.bSlicingRisk = P->bSlicingRisk; E.bSlicingRiskKnown = P->bSlicingRiskKnown; E.bConflict = A.bConflict;
		if (A.Reflection.bSeen && A.Header.bSeen) { if (FactsConflict(A.Reflection, A.Header)) E.bConflict = true; if (!E.bAccessKnown && A.Header.bAccessKnown) E.Access = A.Header.Access; if (!E.bVirtualKnown && A.Header.bVirtualKnown) E.bVirtual = A.Header.bVirtual; if (!E.bResolvedKnown && A.Header.bResolvedKnown) E.bResolved = A.Header.bResolved; if (!E.bTemplateDependentKnown && A.Header.bTemplateDependentKnown) E.bTemplateDependent = A.Header.bTemplateDependent; if (!E.bMultipleInheritanceKnown && A.Header.bMultipleInheritanceKnown) E.bMultipleInheritance = A.Header.bMultipleInheritance; if (!E.bAmbiguousKnown && A.Header.bAmbiguousKnown) E.bAmbiguous = A.Header.bAmbiguous; if (!E.bSlicingRiskKnown && A.Header.bSlicingRiskKnown) E.bSlicingRisk = A.Header.bSlicingRisk; E.bAccessKnown |= A.Header.bAccessKnown; E.bVirtualKnown |= A.Header.bVirtualKnown; E.bResolvedKnown |= A.Header.bResolvedKnown; E.bTemplateDependentKnown |= A.Header.bTemplateDependentKnown; E.bMultipleInheritanceKnown |= A.Header.bMultipleInheritanceKnown; E.bAmbiguousKnown |= A.Header.bAmbiguousKnown; E.bSlicingRiskKnown |= A.Header.bSlicingRiskKnown; }
		E.Reason = E.bConflict ? EAutoBindFamilyReason::ConflictingSources : (ExplicitReasonEdges.Contains(EdgeKey(E.Derived, E.Base)) ? MergeReason(A.Reflection.Reason, A.Header.Reason) : StableEdgeReason(E)); OutGraph.Edges.Add(E);
	}
	for (FAutoBindTypeFamilyEdge& E : OutGraph.Edges)
	{
		const int32* DI = NodeMap.Find(E.Derived.Value); const int32* BI = NodeMap.Find(E.Base.Value); FAutoBindTypeFamilyNode* DN = DI && OutGraph.Nodes.IsValidIndex(*DI) ? &OutGraph.Nodes[*DI] : nullptr; FAutoBindTypeFamilyNode* BN = BI && OutGraph.Nodes.IsValidIndex(*BI) ? &OutGraph.Nodes[*BI] : nullptr;
		const bool bExplicitSourceReason = ExplicitReasonEdges.Contains(EdgeKey(E.Derived, E.Base));
		if (!DN || !BN) { if (!E.bConflict && !bExplicitSourceReason) E.Reason = EAutoBindFamilyReason::UnknownType; } else if (DN->bConflict || BN->bConflict) { E.bConflict = true; E.Reason = EAutoBindFamilyReason::ConflictingSources; } else if (DN->bSlicingRisk || BN->bSlicingRisk) { E.bSlicingRisk = true; if (!E.bConflict && !bExplicitSourceReason) E.Reason = EAutoBindFamilyReason::SlicingRisk; }
		if (!E.bConflict && !HasCompleteHeaderFacts(E, DN, BN) && (E.Reason == EAutoBindFamilyReason::None || IsTopologyReason(E.Reason))) E.Reason = EAutoBindFamilyReason::IncompleteFacts;
	}
	TMap<FString, TArray<int32>> Direct; for (int32 I = 0; I < OutGraph.Edges.Num(); ++I) if (NodeMap.Contains(OutGraph.Edges[I].Derived.Value) && NodeMap.Contains(OutGraph.Edges[I].Base.Value)) Direct.FindOrAdd(OutGraph.Edges[I].Derived.Value).Add(I); for (const TPair<FString, TArray<int32>>& P : Direct) for (const int32 I : P.Value) { FAutoBindTypeFamilyEdge& E = OutGraph.Edges[I]; E.bMultipleInheritance = P.Value.Num() > 1; E.bMultipleInheritanceKnown = true; if (!E.bAmbiguous && !E.bAmbiguousKnown) E.bAmbiguousKnown = true; }
	for (FAutoBindTypeFamilyEdge& E : OutGraph.Edges) { if (E.bConflict) continue; if (const int32* DerivedIndex = NodeMap.Find(E.Derived.Value)) if (const int32* BaseIndex = NodeMap.Find(E.Base.Value)) { FAutoBindTypeFamilyNode* DerivedNode = OutGraph.Nodes.IsValidIndex(*DerivedIndex) ? &OutGraph.Nodes[*DerivedIndex] : nullptr; FAutoBindTypeFamilyNode* BaseNode = OutGraph.Nodes.IsValidIndex(*BaseIndex) ? &OutGraph.Nodes[*BaseIndex] : nullptr; const bool bFactsComplete = E.bAccessKnown && E.bVirtualKnown && E.bResolvedKnown && E.bTemplateDependentKnown && E.bMultipleInheritanceKnown && E.bAmbiguousKnown && E.bSlicingRiskKnown; const bool bHeaderFactsComplete = HasCompleteHeaderFacts(E, DerivedNode, BaseNode); const bool bExplicitSourceReason = ExplicitReasonEdges.Contains(EdgeKey(E.Derived, E.Base)); if (!bExplicitSourceReason && E.Reason == EAutoBindFamilyReason::IncompleteFacts && bFactsComplete && bHeaderFactsComplete) E.Reason = EAutoBindFamilyReason::None; E.Reason = StableEdgeReason(E); } }
	TMap<FString, TArray<int32>> All; for (int32 I = 0; I < OutGraph.Edges.Num(); ++I) if (NodeMap.Contains(OutGraph.Edges[I].Derived.Value) && NodeMap.Contains(OutGraph.Edges[I].Base.Value)) All.FindOrAdd(OutGraph.Edges[I].Derived.Value).Add(I);
	TMap<FString, uint8> Colors; TFunction<bool(const FString&)> Visit = [&](const FString& N) { uint8& C = Colors.FindOrAdd(N); if (C == 1) return false; if (C == 2) return true; C = 1; if (const TArray<int32>* Is = All.Find(N)) for (int32 I : *Is) if (!Visit(OutGraph.Edges[I].Base.Value)) return false; C = 2; return true; }; TArray<FString> AllKeys; All.GetKeys(AllKeys); AllKeys.Sort(); for (const FString& K : AllKeys) if (!Visit(K)) { Diagnostic(OutDiagnostics, TEXT("type-family inheritance cycle")); return false; }
	TMap<FString, TArray<int32>> Topology; TMap<FString, TArray<int32>> Legal; for (int32 I = 0; I < OutGraph.Edges.Num(); ++I) { const FAutoBindTypeFamilyEdge& E = OutGraph.Edges[I]; if (IsTopologyEdge(E)) Topology.FindOrAdd(E.Derived.Value).Add(I); if (E.IsCandidate()) Legal.FindOrAdd(E.Derived.Value).Add(I); }
	OutGraph.NodeIndices = NodeMap; for (const FAutoBindTypeFamilyNode& N : OutGraph.Nodes) { OutGraph.Closure.Add(N.Token.Value, TSet<FString>()); OutGraph.TopologyClosure.Add(N.Token.Value, TSet<FString>()); }
	TFunction<uint8(const TMap<FString, TArray<int32>>&, const FString&, const FString&, TMap<FString, uint8>&)> Count = [&](const TMap<FString, TArray<int32>>& Adj, const FString& Current, const FString& Target, TMap<FString, uint8>& Memo) -> uint8 { if (Current == Target) return 1; if (const uint8* C = Memo.Find(Current)) return *C; uint8 Result = 0; if (const TArray<int32>* Is = Adj.Find(Current)) for (int32 I : *Is) { Result = SaturatingAdd(Result, Count(Adj, OutGraph.Edges[I].Base.Value, Target, Memo)); if (Result >= 2) break; } Memo.Add(Current, Result); return Result; };
	TFunction<void(const FString&, const FString&, TSet<FString>&, EAutoBindFamilySource&)> Sources = [&](const FString& Current, const FString& Target, TSet<FString>& Visiting, EAutoBindFamilySource& Out) { if (Current == Target || Visiting.Contains(Current)) return; Visiting.Add(Current); if (const TArray<int32>* Is = Topology.Find(Current)) for (int32 I : *Is) { TMap<FString, uint8> Memo; if (Count(Topology, OutGraph.Edges[I].Base.Value, Target, Memo) > 0) { Out = Out | OutGraph.Edges[I].Source; Sources(OutGraph.Edges[I].Base.Value, Target, Visiting, Out); } } Visiting.Remove(Current); };
	TFunction<bool(const FString&, const FString&, TSet<FString>&, EAutoBindFamilyReason&, EAutoBindFamilySource&)> Blocker = [&](const FString& Current, const FString& Target, TSet<FString>& Visiting, EAutoBindFamilyReason& Out, EAutoBindFamilySource& OutSources) -> bool { if (Current == Target) { Out = EAutoBindFamilyReason::None; return true; } if (Visiting.Contains(Current)) return false; Visiting.Add(Current); bool Reached = false; EAutoBindFamilyReason Best = EAutoBindFamilyReason::None; if (const TArray<int32>* Is = All.Find(Current)) for (int32 I : *Is) { EAutoBindFamilyReason Child = EAutoBindFamilyReason::None; EAutoBindFamilySource ChildSources = EAutoBindFamilySource::None; if (!Blocker(OutGraph.Edges[I].Base.Value, Target, Visiting, Child, ChildSources)) continue; Reached = true; OutSources = OutSources | ChildSources | OutGraph.Edges[I].Source; Best = MergeReason(Best, OutGraph.Edges[I].IsCandidate() ? Child : StableEdgeReason(OutGraph.Edges[I])); } Visiting.Remove(Current); Out = Best; return Reached; };
	for (const FAutoBindTypeFamilyNode& D : OutGraph.Nodes) for (const FAutoBindTypeFamilyNode& B : OutGraph.Nodes) { FAutoBindFamilyDecision R; if (D.Token.Value == B.Token.Value) { R.bAllowed = true; R.bTopology = true; R.TopologyPathCount = 1; R.LegalPathCount = 1; } else { TMap<FString, uint8> TM, LM; R.TopologyPathCount = Count(Topology, D.Token.Value, B.Token.Value, TM); R.LegalPathCount = Count(Legal, D.Token.Value, B.Token.Value, LM); R.bTopology = R.TopologyPathCount > 0; TSet<FString> V; Sources(D.Token.Value, B.Token.Value, V, R.Sources); EAutoBindFamilyReason Why = EAutoBindFamilyReason::None; EAutoBindFamilySource RawSources = EAutoBindFamilySource::None; const bool Raw = Blocker(D.Token.Value, B.Token.Value, V, Why, RawSources); R.Sources = R.Sources | RawSources; if (R.TopologyPathCount >= 2) R.Reason = EAutoBindFamilyReason::Ambiguous; else if (R.TopologyPathCount == 1 && R.LegalPathCount == 1) R.bAllowed = true; else if (Raw) R.Reason = Why == EAutoBindFamilyReason::None ? EAutoBindFamilyReason::IncompleteFacts : Why; else R.Reason = EAutoBindFamilyReason::NotDerived; } R.ReasonDetail = LexAutoBindFamilyReason(R.Reason); OutGraph.PairDecisions.Add(EdgeKey(D.Token, B.Token), R); if (R.bTopology) OutGraph.TopologyClosure.FindOrAdd(D.Token.Value).Add(B.Token.Value); if (R.bAllowed) OutGraph.Closure.FindOrAdd(D.Token.Value).Add(B.Token.Value); }
	OutGraph.InvalidGraphDecision.Reason = EAutoBindFamilyReason::InvalidGraph; OutGraph.InvalidGraphDecision.ReasonDetail = LexAutoBindFamilyReason(EAutoBindFamilyReason::InvalidGraph); OutGraph.bFrozen = true; OutGraph.bValid = true; return true;
}
}
