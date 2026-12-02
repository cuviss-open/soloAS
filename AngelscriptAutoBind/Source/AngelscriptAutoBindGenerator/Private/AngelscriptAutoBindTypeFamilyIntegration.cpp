// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindTypeFamilyIntegration.h"

#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace AngelscriptAutoBind
{
	namespace
	{
		void AddDiagnostic(TArray<FString>& Diagnostics, const FString& Text)
		{
			Diagnostics.AddUnique(Text);
		}

		void AddFatalDiagnostic(FAutoBindTypeFamilyBuildReport& Report, const FString& Text)
		{
			Report.bFatal = true;
			Report.FatalDiagnostics.AddUnique(Text);
			AddDiagnostic(Report.Diagnostics, Text);
		}

		bool IsPortableTypeFamilyIdentity(const FString& Value)
		{
			if (Value.IsEmpty() || Value.TrimStartAndEnd() != Value) return false;
			for (const TCHAR Character : Value)
			{
				if (FChar::IsWhitespace(Character) || FChar::IsControl(Character)
					|| Character == TEXT('|') || Character == TEXT('=')) return false;
			}
			return true;
		}

		bool IsValidOwnerEntry(const FAutoBindTypeOwnerEntry& Entry)
		{
			return IsPortableTypeFamilyIdentity(Entry.CanonicalName) && !Entry.OwnerModule.IsNone()
				&& IsPortableTypeFamilyIdentity(Entry.OwnerModule.ToString())
				&& (Entry.Usr.IsEmpty() || IsPortableTypeFamilyIdentity(Entry.Usr));
		}

		FString OwnerResolutionText(EAutoBindOwnerResolution Resolution)
		{
			switch (Resolution)
			{
			case EAutoBindOwnerResolution::Conflict: return TEXT("owner-conflict");
			case EAutoBindOwnerResolution::Unresolved: return TEXT("unresolved");
			case EAutoBindOwnerResolution::UnknownType: return TEXT("unknown-type");
			default: return TEXT("none");
			}
		}

		bool IsScriptStructInput(UStruct* Struct)
		{
			return Struct != nullptr && Struct->IsA<UScriptStruct>();
		}

		bool GetScriptStructOwner(UScriptStruct* Struct, FName& OutModule, FString& OutCanonical)
		{
			if (Struct == nullptr || Struct->GetOutermost() == nullptr)
			{
				return false;
			}
			const FString PackageName = Struct->GetOutermost()->GetName();
			constexpr TCHAR ScriptPrefix[] = TEXT("/Script/");
			if (!PackageName.StartsWith(ScriptPrefix))
			{
				return false;
			}
			const FString ModuleName = PackageName.RightChop(UE_ARRAY_COUNT(ScriptPrefix) - 1);
			if (ModuleName.IsEmpty())
			{
				return false;
			}
			OutModule = FName(*ModuleName);
			OutCanonical = FString(Struct->GetPrefixCPP()) + Struct->GetName();
			return !OutCanonical.IsEmpty();
		}

		FAutoBindTypeToken MakeValueToken(const FAutoBindTypeOwnerEntry& Entry)
		{
			return MakeAutoBindTypeToken(EAutoBindStructKind::Value, Entry.OwnerModule, Entry.CanonicalName);
		}

		void AddRejectedRelation(
			FAutoBindTypeFamilyBuildReport& Report,
			const FString& DerivedCanonical,
			const FString& DerivedUsr,
			const FString& BaseCanonical,
			const FString& BaseUsr,
			EAutoBindFamilyReason Reason,
			const FString& Detail);

		void AddReflectionNodeAndEdge(
			UScriptStruct* Struct,
			FAutoBindTypeOwnerRegistry& Registry,
			FAutoBindTypeFamilyGraphBuilder& Builder,
			FAutoBindTypeFamilyBuildReport& Report)
		{
			TArray<FString>& Diagnostics = Report.Diagnostics;
			FName Module;
			FString Canonical;
			if (!GetScriptStructOwner(Struct, Module, Canonical))
			{
				AddDiagnostic(Diagnostics, TEXT("reflection-owner-unknown"));
				return;
			}

			FAutoBindTypeOwnerEntry DerivedEntry;
			DerivedEntry.CanonicalName = Canonical;
			DerivedEntry.OwnerModule = Module;
			DerivedEntry.bDefinitionKnown = true;
			DerivedEntry.bDefinition = true;
			if (!Registry.Register(DerivedEntry, &Diagnostics))
			{
				AddFatalDiagnostic(Report, TEXT("owner-conflict"));
				AddRejectedRelation(Report, DerivedEntry.CanonicalName, DerivedEntry.Usr, TEXT(""), TEXT(""),
					EAutoBindFamilyReason::ConflictingSources, TEXT("reflection-owner-conflict"));
				return;
			}
			EAutoBindOwnerResolution Resolution = EAutoBindOwnerResolution::UnknownType;
			if (!Registry.Resolve(Canonical, FString(), DerivedEntry, Resolution, &Diagnostics))
			{
				AddDiagnostic(Diagnostics, OwnerResolutionText(Resolution));
				if (Resolution == EAutoBindOwnerResolution::Conflict)
				{
					AddFatalDiagnostic(Report, TEXT("owner-conflict"));
					AddRejectedRelation(Report, Canonical, DerivedEntry.Usr, TEXT(""), TEXT(""),
						EAutoBindFamilyReason::ConflictingSources, TEXT("reflection-owner-conflict"));
				}
				return;
			}

			FAutoBindTypeFamilyNode Node;
			Node.Token = MakeValueToken(DerivedEntry);
			Node.Sources = EAutoBindFamilySource::Reflection;
			Node.bReflectionFacet = true;
			Builder.AddNode(Node);

			UStruct* SuperStruct = Struct->GetSuperStruct();
			if (SuperStruct == nullptr || !SuperStruct->IsA<UScriptStruct>())
			{
				return;
			}
			UScriptStruct* Super = static_cast<UScriptStruct*>(SuperStruct);
			FName BaseModule;
			FString BaseCanonical;
			if (!GetScriptStructOwner(Super, BaseModule, BaseCanonical))
			{
				AddDiagnostic(Diagnostics, TEXT("unknown-type"));
				return;
			}
			FAutoBindTypeOwnerEntry BaseEntry;
			BaseEntry.CanonicalName = BaseCanonical;
			BaseEntry.OwnerModule = BaseModule;
			BaseEntry.bDefinitionKnown = true;
			BaseEntry.bDefinition = true;
			if (!Registry.Register(BaseEntry, &Diagnostics))
			{
				AddFatalDiagnostic(Report, TEXT("owner-conflict"));
				AddRejectedRelation(Report, Canonical, DerivedEntry.Usr, BaseCanonical, BaseEntry.Usr,
					EAutoBindFamilyReason::ConflictingSources, TEXT("reflection-base-owner-conflict"));
				return;
			}
			if (!Registry.Resolve(BaseCanonical, FString(), BaseEntry, Resolution, &Diagnostics))
			{
				AddDiagnostic(Diagnostics, OwnerResolutionText(Resolution));
				if (Resolution == EAutoBindOwnerResolution::Conflict)
				{
					AddFatalDiagnostic(Report, TEXT("owner-conflict"));
					AddRejectedRelation(Report, Canonical, DerivedEntry.Usr, BaseCanonical, BaseEntry.Usr,
						EAutoBindFamilyReason::ConflictingSources, TEXT("reflection-base-owner-conflict"));
				}
				return;
			}
			FAutoBindTypeFamilyNode BaseNode;
			BaseNode.Token = MakeValueToken(BaseEntry);
			BaseNode.Sources = EAutoBindFamilySource::Reflection;
			BaseNode.bReflectionFacet = true;
			Builder.AddNode(BaseNode);

			FAutoBindTypeFamilyEdge Edge;
			Edge.Derived = Node.Token;
			Edge.Base = MakeValueToken(BaseEntry);
			Edge.Source = EAutoBindFamilySource::Reflection;
			Edge.DerivedOwnerModule = Module;
			// Reflection supplies existence and directness only. It cannot prove
			// C++ access, virtual-base status, or slicing safety.
			Edge.bResolved = true;
			Edge.bResolvedKnown = true;
			Builder.AddEdge(Edge);
		}

		bool ResolveHeaderIdentity(
			const FAutoBindTypeOwnerRegistry& Registry,
			const FString& Canonical,
			const FString& Usr,
			FAutoBindTypeOwnerEntry& OutEntry,
			TArray<FString>& Diagnostics,
			EAutoBindOwnerResolution* OutResolution = nullptr)
		{
			EAutoBindOwnerResolution Resolution = EAutoBindOwnerResolution::UnknownType;
			if (OutResolution != nullptr) *OutResolution = Resolution;
			if (Registry.Resolve(Canonical, Usr, OutEntry, Resolution, &Diagnostics))
			{
				if (OutResolution != nullptr) *OutResolution = Resolution;
				return true;
			}
			if (OutResolution != nullptr) *OutResolution = Resolution;
			AddDiagnostic(Diagnostics, OwnerResolutionText(Resolution));
			return false;
		}

		void AddRejectedRelation(
			FAutoBindTypeFamilyBuildReport& Report,
			const FString& DerivedCanonical,
			const FString& DerivedUsr,
			const FString& BaseCanonical,
			const FString& BaseUsr,
			EAutoBindFamilyReason Reason,
			const FString& Detail)
		{
			FAutoBindTypeFamilyBuildReport::FRejectedRelation& Rejected = Report.RejectedRelations.AddDefaulted_GetRef();
			Rejected.DerivedCanonicalName = DerivedCanonical;
			Rejected.DerivedUsr = DerivedUsr;
			Rejected.BaseCanonicalName = BaseCanonical;
			Rejected.BaseUsr = BaseUsr;
			Rejected.Reason = Reason;
			Rejected.ReasonDetail = Detail;
			AddDiagnostic(Report.Diagnostics, FString::Printf(TEXT("rejected-relation:%s:%s->%s:%s"),
				LexAutoBindFamilyReason(Reason), *DerivedCanonical, *BaseCanonical, *Detail));
		}

		bool IsKnownAccess(EHeaderAccess Access)
		{
			return Access == EHeaderAccess::Public || Access == EHeaderAccess::Protected || Access == EHeaderAccess::Private;
		}

		bool HasHeaderFacetIdentity(const FHeaderTypeFacetIR& Facet)
		{
			return !Facet.CanonicalName.IsEmpty() && !Facet.OwnerModule.IsEmpty() && !Facet.DeclaringModule.IsEmpty()
				&& Facet.OwnerModule == Facet.DeclaringModule;
		}

		bool HasHeaderEdgeIdentity(const FHeaderInheritanceEdgeIR& Edge)
		{
			return !Edge.DerivedCanonicalName.IsEmpty() && !Edge.BaseCanonicalName.IsEmpty()
				&& !Edge.DeclaringModule.IsEmpty() && !Edge.DerivedOwnerModule.IsEmpty()
				&& Edge.DeclaringModule == Edge.DerivedOwnerModule
				&& ((!Edge.bBaseOwnerKnown && Edge.BaseOwnerModule.IsEmpty())
					|| (Edge.bBaseOwnerKnown && !Edge.BaseOwnerModule.IsEmpty()));
		}

		bool MergeHeaderBool(bool& ExistingValue, bool& ExistingKnown, bool IncomingValue, bool IncomingKnown)
		{
			if (!IncomingKnown)
			{
				return false;
			}
			if (ExistingKnown)
			{
				return ExistingValue != IncomingValue;
			}
			ExistingValue = IncomingValue;
			ExistingKnown = true;
			return false;
		}

		bool MergeHeaderFacet(FHeaderTypeFacetIR& Existing, const FHeaderTypeFacetIR& Incoming)
		{
			// Stable identity is checked before any forward/definition enrichment.
			// A declaration from another target/declaring module is a different
			// fact, never an enrichment of this facet.
			if (Existing.TargetModule != Incoming.TargetModule
				|| Existing.DeclaringModule != Incoming.DeclaringModule
				|| Existing.OwnerModule != Incoming.OwnerModule
				|| Existing.CanonicalName != Incoming.CanonicalName
				|| (!Existing.Usr.IsEmpty() && !Incoming.Usr.IsEmpty() && Existing.Usr != Incoming.Usr))
			{
				return true;
			}
			const bool bExistingDefinition = Existing.bDefinitionKnown && Existing.bDefinition;
			const bool bIncomingDefinition = Incoming.bDefinitionKnown && Incoming.bDefinition;
			bool bConflict = false;

			// A forward declaration is an enrichment placeholder.  It cannot
			// conflict with, or overwrite, a definition's scan facts.
			if (bIncomingDefinition && !bExistingDefinition)
			{
				const FString ExistingUsr = Existing.Usr;
				Existing = Incoming;
				// Keep optional identity evidence discovered on the forward
				// declaration when the definition does not carry a USR.
				if (Existing.Usr.IsEmpty()) Existing.Usr = ExistingUsr;
				return false;
			}
			if (bExistingDefinition && !bIncomingDefinition)
			{
				// A definition-first merge must receive optional identity
				// evidence from a later forward declaration.
				if (Existing.Usr.IsEmpty()) Existing.Usr = Incoming.Usr;
				return false;
			}
			if (!bExistingDefinition && !bIncomingDefinition)
			{
				if (!Existing.bDefinitionKnown && Incoming.bDefinitionKnown)
				{
					Existing.bDefinition = Incoming.bDefinition;
					Existing.bDefinitionKnown = true;
				}
				if (Existing.Usr.IsEmpty()) Existing.Usr = Incoming.Usr;
				return false;
			}

			// Both sides are definitions: known scan facts must agree, while
			// unknown facts are enriched from the other invocation.
			bConflict |= MergeHeaderBool(Existing.bVirtualScanComplete, Existing.bVirtualScanCompleteKnown,
				Incoming.bVirtualScanComplete, Incoming.bVirtualScanCompleteKnown);
			bConflict |= MergeHeaderBool(Existing.bDirectVirtualMethods, Existing.bDirectVirtualMethodsKnown,
				Incoming.bDirectVirtualMethods, Incoming.bDirectVirtualMethodsKnown);
			bConflict |= MergeHeaderBool(Existing.bSlicingRisk, Existing.bSlicingRiskKnown,
				Incoming.bSlicingRisk, Incoming.bSlicingRiskKnown);
			if (Existing.Usr.IsEmpty()) Existing.Usr = Incoming.Usr;
			return bConflict || Existing.OwnerModule != Incoming.OwnerModule
				|| Existing.DeclaringModule != Incoming.DeclaringModule;
		}

		bool MergeHeaderEdge(FHeaderInheritanceEdgeIR& Existing, const FHeaderInheritanceEdgeIR& Incoming)
		{
			if (Existing.TargetModule != Incoming.TargetModule
				|| Existing.DeclaringModule != Incoming.DeclaringModule
				|| Existing.DerivedOwnerModule != Incoming.DerivedOwnerModule
				|| Existing.DerivedCanonicalName != Incoming.DerivedCanonicalName
				|| Existing.BaseCanonicalName != Incoming.BaseCanonicalName
				|| (!Existing.DerivedUsr.IsEmpty() && !Incoming.DerivedUsr.IsEmpty() && Existing.DerivedUsr != Incoming.DerivedUsr)
				|| (!Existing.BaseUsr.IsEmpty() && !Incoming.BaseUsr.IsEmpty() && Existing.BaseUsr != Incoming.BaseUsr))
			{
				return true;
			}
			bool bConflict = false;
			const bool bExistingAccessKnown = IsKnownAccess(Existing.Access);
			const bool bIncomingAccessKnown = IsKnownAccess(Incoming.Access);
			if (bExistingAccessKnown && bIncomingAccessKnown && Existing.Access != Incoming.Access)
			{
				bConflict = true;
			}
			else if (!bExistingAccessKnown && bIncomingAccessKnown)
			{
				Existing.Access = Incoming.Access;
			}
			bConflict |= MergeHeaderBool(Existing.bVirtual, Existing.bVirtualKnown, Incoming.bVirtual, Incoming.bVirtualKnown);
			bConflict |= MergeHeaderBool(Existing.bTemplateDependent, Existing.bTemplateDependentKnown, Incoming.bTemplateDependent, Incoming.bTemplateDependentKnown);
			bConflict |= MergeHeaderBool(Existing.bResolved, Existing.bResolvedKnown, Incoming.bResolved, Incoming.bResolvedKnown);
			if (!Existing.bBaseOwnerKnown && Incoming.bBaseOwnerKnown)
			{
				Existing.BaseOwnerModule = Incoming.BaseOwnerModule;
				Existing.bBaseOwnerKnown = true;
			}
			else if (Existing.bBaseOwnerKnown && Incoming.bBaseOwnerKnown && Existing.BaseOwnerModule != Incoming.BaseOwnerModule)
			{
				bConflict = true;
			}
			if (Existing.DerivedUsr.IsEmpty()) Existing.DerivedUsr = Incoming.DerivedUsr;
			if (Existing.BaseUsr.IsEmpty()) Existing.BaseUsr = Incoming.BaseUsr;
			return bConflict;
		}

		bool AggregateHeaderFacetClosure(
			const FString& Canonical,
			const TMap<FString, FHeaderTypeFacetIR>& Facets,
			const TMap<FString, TSet<FString>>& DirectBases,
			TSet<FString>& Visiting,
			bool& OutVirtual,
			bool& OutSlicingRisk)
		{
			const FHeaderTypeFacetIR* Facet = Facets.Find(Canonical);
			if (Facet == nullptr || !Facet->bDefinitionKnown || !Facet->bDefinition
				|| !Facet->bVirtualScanCompleteKnown || !Facet->bVirtualScanComplete
				|| !Facet->bSlicingRiskKnown || Visiting.Contains(Canonical))
			{
				return false;
			}
			Visiting.Add(Canonical);
			if (!Facet->bDirectVirtualMethodsKnown) { Visiting.Remove(Canonical); return false; }
			OutVirtual |= Facet->bDirectVirtualMethods;
			OutSlicingRisk |= Facet->bSlicingRisk;
			if (const TSet<FString>* Bases = DirectBases.Find(Canonical))
			{
				for (const FString& Base : *Bases)
				{
					if (!AggregateHeaderFacetClosure(Base, Facets, DirectBases, Visiting, OutVirtual, OutSlicingRisk))
					{
						Visiting.Remove(Canonical);
						return false;
					}
				}
			}
			Visiting.Remove(Canonical);
			return true;
		}

		void TokenIdentity(const FAutoBindTypeToken& Token, FString& OutModule, FString& OutCanonical)
		{
			TArray<FString> Parts;
			Token.Value.ParseIntoArray(Parts, TEXT("|"), false);
			if (Parts.Num() == 4)
			{
				OutModule = Parts[2].RightChop(7);
				OutCanonical = Parts[3].RightChop(4);
			}
		}
	}

	bool FAutoBindTypeOwnerRegistry::Register(const FAutoBindTypeOwnerEntry& Entry, TArray<FString>* OutDiagnostics)
	{
		if (!IsValidOwnerEntry(Entry))
		{
			if (OutDiagnostics != nullptr) OutDiagnostics->AddUnique(TEXT("invalid-owner-entry"));
			return false;
		}
		for (FAutoBindTypeOwnerEntry& Existing : Entries)
		{
			if (!Entry.Usr.IsEmpty() && Existing.Usr == Entry.Usr)
			{
				if (Entry.OwnerModule != Existing.OwnerModule
					|| (Entry.bDefinitionKnown && Existing.bDefinitionKnown && Entry.bDefinition != Existing.bDefinition))
				{
					Existing.bConflict = true;
					if (OutDiagnostics != nullptr) OutDiagnostics->AddUnique(TEXT("owner-conflict"));
					return false;
				}
				if (!Entry.bDefinitionKnown || !Existing.bDefinitionKnown)
				{
					Existing.bDefinitionKnown |= Entry.bDefinitionKnown;
					if (Entry.bDefinitionKnown) Existing.bDefinition = Entry.bDefinition;
				}
				if (Existing.CanonicalName != Entry.CanonicalName && !Existing.CanonicalName.IsEmpty()
					&& !Entry.CanonicalName.IsEmpty())
				{
					Existing.bConflict = true;
					if (OutDiagnostics != nullptr) OutDiagnostics->AddUnique(TEXT("owner-conflict"));
					return false;
				}
				Existing.CanonicalName = Entry.CanonicalName;
				Existing.bConflict |= Entry.bConflict;
				return true;
			}
		}

		int32 CanonicalCount = 0;
		int32 CanonicalUnknownUsrIndex = INDEX_NONE;
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			if (Entries[Index].CanonicalName != Entry.CanonicalName) continue;
			if (Entries[Index].OwnerModule != Entry.OwnerModule
				&& (Entries[Index].Usr.IsEmpty() || Entry.Usr.IsEmpty()))
			{
				Entries[Index].bConflict = true;
				if (OutDiagnostics != nullptr) OutDiagnostics->AddUnique(TEXT("owner-conflict"));
				return false;
			}
			++CanonicalCount;
			if (Entries[Index].Usr.IsEmpty()) CanonicalUnknownUsrIndex = Index;
		}
		if (CanonicalCount == 1 && CanonicalUnknownUsrIndex != INDEX_NONE)
		{
			FAutoBindTypeOwnerEntry& Existing = Entries[CanonicalUnknownUsrIndex];
			if (Existing.OwnerModule != Entry.OwnerModule
				|| (Existing.bDefinitionKnown && Entry.bDefinitionKnown && Existing.bDefinition != Entry.bDefinition))
			{
				Existing.bConflict = true;
				if (OutDiagnostics != nullptr) OutDiagnostics->AddUnique(TEXT("owner-conflict"));
				return false;
			}
			Existing.Usr = Entry.Usr;
			Existing.bDefinitionKnown |= Entry.bDefinitionKnown;
			if (Entry.bDefinitionKnown) Existing.bDefinition = Entry.bDefinition;
			Existing.bConflict |= Entry.bConflict;
			return true;
		}
		if (CanonicalCount == 1 && Entry.Usr.IsEmpty())
		{
			FAutoBindTypeOwnerEntry& Existing = Entries[Entries.IndexOfByPredicate([&Entry](const FAutoBindTypeOwnerEntry& Candidate)
			{
				return Candidate.CanonicalName == Entry.CanonicalName;
			})];
			if (Existing.OwnerModule != Entry.OwnerModule
				|| (Existing.bDefinitionKnown && Entry.bDefinitionKnown && Existing.bDefinition != Entry.bDefinition))
			{
				Existing.bConflict = true;
				if (OutDiagnostics != nullptr) OutDiagnostics->AddUnique(TEXT("owner-conflict"));
				return false;
			}
			Existing.bDefinitionKnown |= Entry.bDefinitionKnown;
			if (Entry.bDefinitionKnown) Existing.bDefinition = Entry.bDefinition;
			return true;
		}
		Entries.Add(Entry);
		return true;
	}

	bool FAutoBindTypeOwnerRegistry::Resolve(
		const FString& CanonicalName,
		const FString& Usr,
		FAutoBindTypeOwnerEntry& OutEntry,
		EAutoBindOwnerResolution& OutResolution,
		TArray<FString>* OutDiagnostics) const
	{
		OutEntry = FAutoBindTypeOwnerEntry();
		OutResolution = EAutoBindOwnerResolution::UnknownType;
		TArray<const FAutoBindTypeOwnerEntry*> Matches;
		if (!Usr.IsEmpty())
		{
			for (const FAutoBindTypeOwnerEntry& Entry : Entries)
			{
				if (Entry.Usr == Usr) Matches.Add(&Entry);
			}
		}
		// A supplied USR is an exact identity query.  Falling back to a
		// same-spelled canonical name would silently bind a different entity.
		if (Usr.IsEmpty() && Matches.IsEmpty() && !CanonicalName.IsEmpty())
		{
			for (const FAutoBindTypeOwnerEntry& Entry : Entries)
			{
				if (Entry.CanonicalName == CanonicalName) Matches.Add(&Entry);
			}
		}
		if (Matches.IsEmpty())
		{
			if (OutDiagnostics != nullptr) OutDiagnostics->AddUnique(TEXT("unknown-type"));
			return false;
		}
		if (Matches.Num() != 1 || Matches[0]->bConflict)
		{
			OutResolution = EAutoBindOwnerResolution::Conflict;
			if (OutDiagnostics != nullptr) OutDiagnostics->AddUnique(TEXT("owner-conflict"));
			return false;
		}
		OutEntry = *Matches[0];
		if (!OutEntry.bDefinitionKnown || !OutEntry.bDefinition)
		{
			OutResolution = EAutoBindOwnerResolution::Unresolved;
			if (OutDiagnostics != nullptr) OutDiagnostics->AddUnique(TEXT("unresolved"));
			return false;
		}
		OutResolution = EAutoBindOwnerResolution::Resolved;
		return true;
	}

	FAutoBindTypeFamilyBuildReport FAutoBindTypeFamilyIntegration::Build(
		const TArray<UStruct*>& ReflectedTypes,
		const TArray<FHeaderFrontendResult>& HeaderResults,
		FAutoBindTypeOwnerRegistry& OwnerRegistry)
	{
		FAutoBindTypeFamilyBuildReport Report;
		FAutoBindTypeFamilyGraphBuilder Builder;
		for (UStruct* Struct : ReflectedTypes)
		{
			if (Struct == nullptr)
			{
				AddDiagnostic(Report.Diagnostics, TEXT("unknown-type"));
				AddRejectedRelation(Report, TEXT(""), TEXT(""), TEXT(""), TEXT(""),
					EAutoBindFamilyReason::UnknownType, TEXT("unknown-type"));
				continue;
			}
			if (Struct->IsA<UClass>())
			{
				AddDiagnostic(Report.Diagnostics, TEXT("object-type-out-of-scope"));
				AddRejectedRelation(Report, Struct->GetName(), TEXT(""), TEXT(""), TEXT(""),
					EAutoBindFamilyReason::UnknownType, TEXT("object-type-out-of-scope"));
				continue;
			}
			if (!IsScriptStructInput(Struct))
			{
				AddDiagnostic(Report.Diagnostics, TEXT("unsupported-struct-kind"));
				AddRejectedRelation(Report, Struct->GetName(), TEXT(""), TEXT(""), TEXT(""),
					EAutoBindFamilyReason::UnknownType, TEXT("unsupported-struct-kind"));
				continue;
			}
			AddReflectionNodeAndEdge(static_cast<UScriptStruct*>(Struct), OwnerRegistry, Builder, Report);
		}

		TMap<FString, FHeaderTypeFacetIR> Facets;
		TMap<FString, TSet<FString>> DirectBaseNames;
		TMap<FString, FAutoBindTypeOwnerEntry> ResolvedOwners;
		TMap<FString, FHeaderInheritanceEdgeIR> HeaderEdgeFacts;
		TSet<FString> ConflictingEdgeKeys;
		for (const FHeaderFrontendResult& Result : HeaderResults)
		{
			if (!Result.bSuccess)
			{
				AddFatalDiagnostic(Report, TEXT("header-frontend-failed"));
				continue;
			}
			for (const FHeaderTypeFacetIR& Facet : Result.TypeFacets)
			{
				if (!HasHeaderFacetIdentity(Facet))
				{
					AddFatalDiagnostic(Report, TEXT("malformed-type-facet-identity"));
					AddRejectedRelation(Report, Facet.CanonicalName, Facet.Usr, TEXT(""), TEXT(""),
						EAutoBindFamilyReason::ConflictingSources, TEXT("malformed-type-facet-identity"));
					continue;
				}
				FAutoBindTypeOwnerEntry Owner;
				EAutoBindOwnerResolution Resolution = EAutoBindOwnerResolution::UnknownType;
				if (!ResolveHeaderIdentity(OwnerRegistry, Facet.CanonicalName, Facet.Usr, Owner, Report.Diagnostics, &Resolution))
				{
					if (Resolution == EAutoBindOwnerResolution::Conflict)
					{
						AddFatalDiagnostic(Report, TEXT("owner-conflict"));
					}
					AddRejectedRelation(Report, Facet.CanonicalName, Facet.Usr, TEXT(""), TEXT(""),
						Resolution == EAutoBindOwnerResolution::Unresolved ? EAutoBindFamilyReason::Unresolved : EAutoBindFamilyReason::UnknownType,
						OwnerResolutionText(Resolution));
					AddDiagnostic(Report.Diagnostics, TEXT("rejected-facet"));
					continue;
				}
				const FString TokenKey = MakeValueToken(Owner).Value;
				if (FName(*Facet.OwnerModule) != Owner.OwnerModule)
				{
					AddFatalDiagnostic(Report, TEXT("owner-conflict"));
					AddRejectedRelation(Report, Facet.CanonicalName, Facet.Usr, TEXT(""), TEXT(""),
						EAutoBindFamilyReason::ConflictingSources, TEXT("owner-conflict"));
					continue;
				}
				if (FHeaderTypeFacetIR* Existing = Facets.Find(TokenKey))
				{
					if (MergeHeaderFacet(*Existing, Facet))
					{
						AddFatalDiagnostic(Report, TEXT("conflicting-type-facet"));
						AddRejectedRelation(Report, Facet.CanonicalName, Facet.Usr, TEXT(""), TEXT(""),
							EAutoBindFamilyReason::ConflictingSources, TEXT("conflicting-type-facet"));
					}
					continue;
				}
				Facets.Add(TokenKey, Facet);
				ResolvedOwners.Add(TokenKey, Owner);
			}
		}
		for (const FHeaderFrontendResult& Result : HeaderResults)
		{
			if (!Result.bSuccess) continue;
			for (const FHeaderInheritanceEdgeIR& HeaderEdge : Result.InheritanceEdges)
			{
				if (!HasHeaderEdgeIdentity(HeaderEdge))
				{
					AddFatalDiagnostic(Report, TEXT("malformed-inheritance-edge-identity"));
					AddRejectedRelation(Report, HeaderEdge.DerivedCanonicalName, HeaderEdge.DerivedUsr,
						HeaderEdge.BaseCanonicalName, HeaderEdge.BaseUsr, EAutoBindFamilyReason::ConflictingSources,
						TEXT("malformed-inheritance-edge-identity"));
					continue;
				}
				FAutoBindTypeOwnerEntry DerivedOwner;
				FAutoBindTypeOwnerEntry BaseOwner;
				EAutoBindOwnerResolution DerivedResolution = EAutoBindOwnerResolution::UnknownType;
				EAutoBindOwnerResolution BaseResolution = EAutoBindOwnerResolution::UnknownType;
				const bool bDerivedResolved = ResolveHeaderIdentity(OwnerRegistry, HeaderEdge.DerivedCanonicalName, HeaderEdge.DerivedUsr, DerivedOwner, Report.Diagnostics, &DerivedResolution);
				const bool bBaseResolved = ResolveHeaderIdentity(OwnerRegistry, HeaderEdge.BaseCanonicalName, HeaderEdge.BaseUsr, BaseOwner, Report.Diagnostics, &BaseResolution);
				if (!bDerivedResolved || !bBaseResolved)
				{
					if ((!bDerivedResolved && DerivedResolution == EAutoBindOwnerResolution::Conflict)
						|| (!bBaseResolved && BaseResolution == EAutoBindOwnerResolution::Conflict))
					{
						AddFatalDiagnostic(Report, TEXT("owner-conflict"));
					}
					const EAutoBindFamilyReason Reason = (!bDerivedResolved && DerivedResolution == EAutoBindOwnerResolution::Unresolved)
						|| (!bBaseResolved && BaseResolution == EAutoBindOwnerResolution::Unresolved)
						? EAutoBindFamilyReason::Unresolved
						: EAutoBindFamilyReason::UnknownType;
					AddRejectedRelation(Report, HeaderEdge.DerivedCanonicalName, HeaderEdge.DerivedUsr,
						HeaderEdge.BaseCanonicalName, HeaderEdge.BaseUsr, Reason, LexAutoBindFamilyReason(Reason));
					continue;
				}
				if (FName(*HeaderEdge.DerivedOwnerModule) != DerivedOwner.OwnerModule
					|| (HeaderEdge.bBaseOwnerKnown && FName(*HeaderEdge.BaseOwnerModule) != BaseOwner.OwnerModule))
				{
					AddFatalDiagnostic(Report, TEXT("owner-conflict"));
					AddRejectedRelation(Report, HeaderEdge.DerivedCanonicalName, HeaderEdge.DerivedUsr,
						HeaderEdge.BaseCanonicalName, HeaderEdge.BaseUsr, EAutoBindFamilyReason::ConflictingSources,
						TEXT("owner-conflict"));
					continue;
				}
				const FAutoBindTypeToken DerivedToken = MakeValueToken(DerivedOwner);
				const FAutoBindTypeToken BaseToken = MakeValueToken(BaseOwner);
				DirectBaseNames.FindOrAdd(DerivedToken.Value).Add(BaseToken.Value);
				const FString EdgeKey = DerivedToken.Value + TEXT("\x1f") + BaseToken.Value;
				if (ConflictingEdgeKeys.Contains(EdgeKey)) continue;
				if (FHeaderInheritanceEdgeIR* Existing = HeaderEdgeFacts.Find(EdgeKey))
				{
					if (MergeHeaderEdge(*Existing, HeaderEdge))
					{
						ConflictingEdgeKeys.Add(EdgeKey);
						HeaderEdgeFacts.Remove(EdgeKey);
						if (TSet<FString>* Bases = DirectBaseNames.Find(DerivedToken.Value))
						{
							Bases->Remove(BaseToken.Value);
							if (Bases->IsEmpty()) DirectBaseNames.Remove(DerivedToken.Value);
						}
						AddFatalDiagnostic(Report, TEXT("conflicting-header-edge"));
						AddRejectedRelation(Report, HeaderEdge.DerivedCanonicalName, HeaderEdge.DerivedUsr,
							HeaderEdge.BaseCanonicalName, HeaderEdge.BaseUsr, EAutoBindFamilyReason::ConflictingSources,
							TEXT("conflicting-header-edge"));
					}
				}
				else
				{
					HeaderEdgeFacts.Add(EdgeKey, HeaderEdge);
				}
			}
		}
		TArray<FString> FacetKeys;
		Facets.GetKeys(FacetKeys);
		FacetKeys.Sort();
		for (const FString& TokenKey : FacetKeys)
		{
			const FHeaderTypeFacetIR& Facet = Facets[TokenKey];
			const FAutoBindTypeOwnerEntry& Owner = ResolvedOwners[TokenKey];
			if (!Facet.bDefinitionKnown || !Facet.bDefinition)
			{
				AddDiagnostic(Report.Diagnostics, TEXT("unresolved-facet"));
			}
			FAutoBindTypeFamilyNode Node;
			Node.Token = MakeValueToken(Owner);
			Node.Sources = EAutoBindFamilySource::Header;
			Node.bHeaderFacet = true;
			bool bVirtual = false;
			bool bSlicingRisk = false;
			TSet<FString> Visiting;
			const bool bComplete = AggregateHeaderFacetClosure(TokenKey, Facets, DirectBaseNames, Visiting, bVirtual, bSlicingRisk);
			Node.bHeaderVirtual = bComplete && bVirtual;
			Node.bSlicingRisk = bComplete && bSlicingRisk;
			Node.bHeaderVirtualScanComplete = bComplete;
			Node.bHeaderSlicingRiskKnown = bComplete;
			Builder.AddNode(Node);
		}
		TArray<FString> HeaderEdgeKeys;
		HeaderEdgeFacts.GetKeys(HeaderEdgeKeys);
		HeaderEdgeKeys.Sort();
		for (const FString& EdgeKey : HeaderEdgeKeys)
		{
			const FHeaderInheritanceEdgeIR& HeaderEdge = HeaderEdgeFacts[EdgeKey];
			FAutoBindTypeOwnerEntry DerivedOwner;
			FAutoBindTypeOwnerEntry BaseOwner;
			if (!ResolveHeaderIdentity(OwnerRegistry, HeaderEdge.DerivedCanonicalName, HeaderEdge.DerivedUsr, DerivedOwner, Report.Diagnostics)
				|| !ResolveHeaderIdentity(OwnerRegistry, HeaderEdge.BaseCanonicalName, HeaderEdge.BaseUsr, BaseOwner, Report.Diagnostics)) continue;
			const FAutoBindTypeToken DerivedToken = MakeValueToken(DerivedOwner);
			const FAutoBindTypeToken BaseToken = MakeValueToken(BaseOwner);
			FAutoBindTypeFamilyEdge Edge;
			Edge.Derived = DerivedToken;
			Edge.Base = BaseToken;
			Edge.Source = EAutoBindFamilySource::Header;
			TArray<FString> DerivedParts;
			DerivedToken.Value.ParseIntoArray(DerivedParts, TEXT("|"), false);
			if (DerivedParts.Num() == 4) Edge.DerivedOwnerModule = FName(*DerivedParts[2].RightChop(7));
			Edge.Access = HeaderEdge.Access == EHeaderAccess::Public ? EAutoBindFamilyAccess::Public : HeaderEdge.Access == EHeaderAccess::Protected ? EAutoBindFamilyAccess::Protected : HeaderEdge.Access == EHeaderAccess::Private ? EAutoBindFamilyAccess::Private : EAutoBindFamilyAccess::Unknown;
			Edge.bAccessKnown = HeaderEdge.Access != EHeaderAccess::Invalid && HeaderEdge.Access != EHeaderAccess::None;
			Edge.bVirtual = HeaderEdge.bVirtual; Edge.bVirtualKnown = HeaderEdge.bVirtualKnown;
			Edge.bResolved = HeaderEdge.bResolved; Edge.bResolvedKnown = HeaderEdge.bResolvedKnown;
			Edge.bTemplateDependent = HeaderEdge.bTemplateDependent; Edge.bTemplateDependentKnown = HeaderEdge.bTemplateDependentKnown;
			const TSet<FString>* DirectBases = DirectBaseNames.Find(DerivedToken.Value);
			Edge.bMultipleInheritance = DirectBases != nullptr && DirectBases->Num() > 1;
			Edge.bMultipleInheritanceKnown = DirectBases != nullptr;
			// Multiple direct bases are a structural fact, not proof that this
			// particular edge is ambiguous.  Ambiguity is established only by
			// Core's transitive path analysis.
			Edge.bAmbiguous = false;
			Edge.bAmbiguousKnown = DirectBases != nullptr;
			bool bVirtual = false;
			bool bSlicingRisk = false;
			TSet<FString> Visiting;
			const bool bHeaderClosureComplete = AggregateHeaderFacetClosure(DerivedToken.Value, Facets, DirectBaseNames, Visiting, bVirtual, bSlicingRisk);
			if (bHeaderClosureComplete)
			{
				Edge.bSlicingRisk = bSlicingRisk;
				Edge.bSlicingRiskKnown = true;
			}
			else
			{
				// An incomplete ancestor scan cannot be treated as a negative
				// virtual/slicing fact; Core will reject conversion as incomplete.
				Edge.bVirtualKnown = false;
				Edge.bSlicingRiskKnown = false;
			}
			Builder.AddEdge(Edge);
		}
		auto RejectedIdentityKey = [&OwnerRegistry](const FString& Canonical, const FString& Usr)
		{
			TArray<FString> Modules;
			for (const FAutoBindTypeOwnerEntry& Entry : OwnerRegistry.GetEntries())
			{
				const bool bMatches = !Usr.IsEmpty() ? Entry.Usr == Usr : Entry.CanonicalName == Canonical;
				if (bMatches) Modules.AddUnique(Entry.OwnerModule.ToString());
			}
			Modules.Sort();
			FString ModuleKey;
			for (const FString& Module : Modules)
			{
				ModuleKey += FString::Printf(TEXT("%d#%s"), Module.Len(), *Module);
			}
			return ModuleKey + FString::Printf(TEXT("%d#%s%d#%s"),
				Canonical.Len(), *Canonical, Usr.Len(), *Usr);
		};
		Report.RejectedRelations.Sort([&RejectedIdentityKey](const FAutoBindTypeFamilyBuildReport::FRejectedRelation& Left, const FAutoBindTypeFamilyBuildReport::FRejectedRelation& Right)
		{
			const FString LeftDerived = RejectedIdentityKey(Left.DerivedCanonicalName, Left.DerivedUsr);
			const FString RightDerived = RejectedIdentityKey(Right.DerivedCanonicalName, Right.DerivedUsr);
			if (LeftDerived != RightDerived) return LeftDerived < RightDerived;
			const FString LeftBase = RejectedIdentityKey(Left.BaseCanonicalName, Left.BaseUsr);
			const FString RightBase = RejectedIdentityKey(Right.BaseCanonicalName, Right.BaseUsr);
			if (LeftBase != RightBase) return LeftBase < RightBase;
			if (static_cast<uint8>(Left.Reason) != static_cast<uint8>(Right.Reason)) return static_cast<uint8>(Left.Reason) < static_cast<uint8>(Right.Reason);
			return Left.ReasonDetail < Right.ReasonDetail;
		});
		Report.Diagnostics.Sort();
		Report.FatalDiagnostics.Sort();
		const bool bGraphFrozen = Builder.Freeze(Report.Graph, &Report.Diagnostics);
		if (!bGraphFrozen)
		{
			AddFatalDiagnostic(Report, TEXT("invalid-graph"));
		}
		Report.Diagnostics.Sort();
		Report.FatalDiagnostics.Sort();
		Report.bSuccess = bGraphFrozen && !Report.bFatal;
		return Report;
	}

	FAutoBindConversionPlan FAutoBindTypeFamilyIntegration::MakeConversionPlan(const FAutoBindTypeFamilyGraph& Graph)
	{
		FAutoBindConversionPlan Plan;
		struct FRejectedWithStableKey
		{
			FString Key;
			FAutoBindTypeFamilyBuildReport::FRejectedRelation Relation;
		};
		TArray<FRejectedWithStableKey> Rejected;
		if (!Graph.IsValid())
		{
			Plan.Diagnostics.Add(TEXT("invalid-graph"));
			return Plan;
		}
		for (const FAutoBindTypeFamilyEdge& Edge : Graph.GetEdges())
		{
			const FAutoBindFamilyDecision ConversionDecision = Graph.EvaluateConversion(Edge.Derived, Edge.Base);
			if (!Edge.IsCandidate() || !ConversionDecision.bAllowed)
			{
				FRejectedWithStableKey& RejectedEntry = Rejected.AddDefaulted_GetRef();
				FAutoBindTypeFamilyBuildReport::FRejectedRelation& RejectedRelation = RejectedEntry.Relation;
				RejectedRelation.Reason = ConversionDecision.Reason != EAutoBindFamilyReason::None ? ConversionDecision.Reason
					: (Edge.Reason == EAutoBindFamilyReason::None ? EAutoBindFamilyReason::IncompleteFacts : Edge.Reason);
				RejectedRelation.ReasonDetail = ConversionDecision.ReasonDetail.IsEmpty()
					? (Edge.ReasonDetail.IsEmpty() ? LexAutoBindFamilyReason(RejectedRelation.Reason) : Edge.ReasonDetail)
					: ConversionDecision.ReasonDetail;
				FString UnusedModule;
				TokenIdentity(Edge.Derived, UnusedModule, RejectedRelation.DerivedCanonicalName);
				TokenIdentity(Edge.Base, UnusedModule, RejectedRelation.BaseCanonicalName);
				// The public rejected record predates module fields. Keep its
				// presentation stable, but sort by complete value tokens so two
				// same-spelled cross-module types can never compare equal.
				RejectedEntry.Key = Edge.Derived.Value + TEXT("\x1f") + Edge.Base.Value
					+ TEXT("\x1f") + LexAutoBindFamilyReason(RejectedRelation.Reason)
					+ TEXT("\x1f") + RejectedRelation.ReasonDetail;
				Plan.Diagnostics.Add(FString::Printf(TEXT("rejected-direct-edge:%s:%s->%s"),
					LexAutoBindFamilyReason(RejectedRelation.Reason), *RejectedRelation.DerivedCanonicalName, *RejectedRelation.BaseCanonicalName));
				continue;
			}
			FAutoBindConversionItem& Item = Plan.Items.AddDefaulted_GetRef();
			Item.Derived = Edge.Derived;
			Item.Base = Edge.Base;
			Item.DerivedShardOwner = Edge.DerivedOwnerModule;
			{
				TArray<FString> Parts;
				Edge.Base.Value.ParseIntoArray(Parts, TEXT("|"), false);
				if (Parts.Num() == 4) Item.BaseDeclarationDependency = FName(*Parts[2].RightChop(7));
			}
		}
		Rejected.Sort([](const FRejectedWithStableKey& Left, const FRejectedWithStableKey& Right)
		{
			return Left.Key < Right.Key;
		});
		for (const FRejectedWithStableKey& Entry : Rejected)
		{
			Plan.RejectedRelations.Add(Entry.Relation);
		}
		Plan.Diagnostics.Sort();
		return Plan;
	}

	bool FAutoBindTypeFamilyIntegration::EvaluateRules(
		const FAutoBindTypeFamilyGraph& Graph,
		const TArray<FAutoBindRelationRule>& Rules,
		const FAutoBindTypeToken& Candidate,
		bool bTargetModuleEnabled,
		TArray<FString>* OutDiagnostics)
	{
		if (OutDiagnostics != nullptr) OutDiagnostics->Reset();
		if (!Graph.IsValid()) return false;
		if (!Candidate.IsValid() || Graph.FindNode(Candidate) == nullptr)
		{
			if (OutDiagnostics != nullptr)
			{
				OutDiagnostics->Add(FString::Printf(TEXT("unknown-target:%s"), *Candidate.Value));
			}
			return false;
		}
		if (!bTargetModuleEnabled)
		{
			if (OutDiagnostics != nullptr)
			{
				OutDiagnostics->Add(FString::Printf(TEXT("target-module-disabled:%s"), *Candidate.Value));
			}
			return false;
		}
		bool bAllowed = false;
		for (const FAutoBindRelationRule& Rule : Rules)
		{
			if (!Rule.Type.IsValid() || Graph.FindNode(Rule.Type) == nullptr)
			{
				if (OutDiagnostics != nullptr)
				{
					OutDiagnostics->AddUnique(FString::Printf(TEXT("unknown-rule-target:%s"), *Rule.Type.Value));
				}
				continue;
			}
			const bool bMatch = Rule.Kind == EAutoBindRelationRuleKind::Exact
				? Rule.Type.Value == Candidate.Value
				: Rule.Type.Value == Candidate.Value || Graph.EvaluateSubtreeRelation(Candidate, Rule.Type).bAllowed;
			if (!bMatch) continue;
			if (!Rule.bAllow) return false;
			bAllowed = true;
		}
		return bAllowed;
	}

	FAutoBindRelationClassification FAutoBindTypeFamilyIntegration::Classify(
		const FAutoBindTypeFamilyGraph& Graph,
		const FAutoBindTypeToken& Derived,
		const FAutoBindTypeToken& Base)
	{
		FAutoBindRelationClassification Result;
		Result.TopologyDecision = Graph.EvaluateSubtreeRelation(Derived, Base);
		Result.ConversionDecision = Graph.EvaluateConversion(Derived, Base);
		const FAutoBindFamilyDecision CoreClassification = Graph.ClassifyRelation(Derived, Base);
		if (CoreClassification.Reason != EAutoBindFamilyReason::None
			&& Result.ConversionDecision.Reason == EAutoBindFamilyReason::None)
		{
			Result.ConversionDecision = CoreClassification;
		}
		for (const FAutoBindTypeFamilyEdge& Edge : Graph.GetEdges())
		{
			if (Edge.Derived.Value != Derived.Value || Edge.Base.Value != Base.Value) continue;
			Result.bHasDirectEdge = true;
			Result.DirectEdgeReason = CoreClassification.Reason != EAutoBindFamilyReason::None
				? CoreClassification.Reason : Edge.Reason;
			Result.Access = Edge.Access;
			Result.bVirtual = Edge.bVirtual;
			Result.bMultipleInheritance = Edge.bMultipleInheritance;
			Result.bTemplateDependent = Edge.bTemplateDependent;
			Result.bUnresolved = Edge.bResolvedKnown && !Edge.bResolved;
			Result.bConflict = Edge.bConflict;
			Result.bSlicingRisk = Edge.bSlicingRisk;
			Result.bIncomplete = !Edge.bAccessKnown || !Edge.bVirtualKnown || !Edge.bResolvedKnown
				|| !Edge.bTemplateDependentKnown || !Edge.bMultipleInheritanceKnown || !Edge.bAmbiguousKnown
				|| !Edge.bSlicingRiskKnown
				|| Result.ConversionDecision.Reason == EAutoBindFamilyReason::IncompleteFacts;
			break;
		}
		return Result;
	}
}
