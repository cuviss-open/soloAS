// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptAutoBindSurfaceReport.h"
#include "AngelscriptAutoBindTypeMetadata.h"

namespace AngelscriptAutoBind
{
	namespace
	{
		bool IsPortableValue(const FString& Value)
		{
			return !Value.IsEmpty() && !Value.Contains(TEXT("\n")) && !Value.Contains(TEXT("\r"))
				&& !Value.Contains(TEXT("\\")) && !Value.Contains(TEXT(":"))
				&& !Value.StartsWith(TEXT("/"));
		}

		bool ContainsMachinePath(const FString& Value)
		{
			return Value.Contains(TEXT("\\")) || Value.Contains(TEXT(":/")) || Value.StartsWith(TEXT("/"));
		}

		bool IsSha256(const FString& Value)
		{
			if (Value.Len() != 64) { return false; }
			for (const TCHAR Character : Value)
			{
				if (!((Character >= TEXT('0') && Character <= TEXT('9'))
					|| (Character >= TEXT('a') && Character <= TEXT('f'))
					|| (Character >= TEXT('A') && Character <= TEXT('F')))) { return false; }
			}
			return true;
		}

		void AddDiagnostic(TArray<FAutoBindSurfaceDiagnostic>* Out, const TCHAR* Code, const TCHAR* Message)
		{
			if (Out != nullptr)
			{
				FAutoBindSurfaceDiagnostic Diagnostic;
				Diagnostic.Code = Code;
				Diagnostic.Message = Message;
				Out->Add(MoveTemp(Diagnostic));
			}
		}
	}

	int32 FAutoBindSurfaceCounts::Discovered() const
	{
		return AutoBind + Existing + ReflectedFallback + Curated + Unsupported + Unresolved;
	}

	bool FAutoBindSurfaceCounts::IsConserved() const
	{
		return AutoBind >= 0 && Existing >= 0 && ReflectedFallback >= 0 && Curated >= 0
			&& Unsupported >= 0 && Unresolved >= 0 && DiscoveredCount == Discovered();
	}

	int32& FAutoBindSurfaceCounts::At(EAutoBindSurfaceBucket Bucket)
	{
		switch (Bucket)
		{
		case EAutoBindSurfaceBucket::AutoBind: return AutoBind;
		case EAutoBindSurfaceBucket::Existing: return Existing;
		case EAutoBindSurfaceBucket::ReflectedFallback: return ReflectedFallback;
		case EAutoBindSurfaceBucket::Curated: return Curated;
		case EAutoBindSurfaceBucket::Unsupported: return Unsupported;
		case EAutoBindSurfaceBucket::Unresolved: return Unresolved;
		default: return Unresolved;
		}
	}

	int32 FAutoBindSurfaceCounts::At(EAutoBindSurfaceBucket Bucket) const
	{
		return const_cast<FAutoBindSurfaceCounts*>(this)->At(Bucket);
	}

	bool ValidateSurfaceSnapshot(const FAutoBindSurfaceSnapshot& Snapshot, TArray<FAutoBindSurfaceDiagnostic>* OutDiagnostics)
	{
		bool bValid = true;
		auto Require = [&bValid, OutDiagnostics](bool Condition, const TCHAR* Code, const TCHAR* Message)
		{
			if (!Condition)
			{
				AddDiagnostic(OutDiagnostics, Code, Message);
				bValid = false;
			}
		};
		Require(IsPortableValue(Snapshot.Module), TEXT("invalid-module"), TEXT("module must be portable"));
		Require(IsPortableValue(Snapshot.EngineProfile), TEXT("invalid-profile"), TEXT("engine profile must be portable"));
		Require(IsPortableValue(Snapshot.FrontendVersion), TEXT("invalid-frontend"), TEXT("frontend version must be portable"));
		Require(Snapshot.GenerationEpoch > 0, TEXT("invalid-epoch"), TEXT("generation epoch must be non-zero"));
		Require(Snapshot.Counts.IsConserved(), TEXT("invalid-count"), TEXT("surface counts must be non-negative"));
		Require(Snapshot.Counts.DiscoveredCount == Snapshot.Counts.Discovered(), TEXT("count-mismatch"), TEXT("discovered count must equal all six buckets"));
		Require(Snapshot.UnknownDynamicTagCount >= 0, TEXT("invalid-tag-count"), TEXT("unknown dynamic tag count must be non-negative"));
		Require(Snapshot.RelationEdgeCount >= 0, TEXT("invalid-edge-count"), TEXT("relation edge count must be non-negative"));
		int32 ReportUnknownCount = 0;
		TSet<FString> SeenFamilyEpochs;
		for (const FAutoBindDynamicFamilyReport& Report : Snapshot.DynamicFamilyReports)
		{
			Require(IsValidAutoBindFamilyTokenValue(Report.FamilyToken), TEXT("invalid-family-report"), TEXT("dynamic family token must be a valid stable token"));
			Require(Report.Epoch > 0 && Report.Epoch == Snapshot.GenerationEpoch, TEXT("invalid-family-report"), TEXT("dynamic family epoch must equal generation epoch"));
			const FString FamilyEpoch = FString::Printf(TEXT("%s#%llu"), *Report.FamilyToken, static_cast<unsigned long long>(Report.Epoch));
			Require(!SeenFamilyEpochs.Contains(FamilyEpoch), TEXT("duplicate-family-report"), TEXT("dynamic family and epoch may be reported only once"));
			SeenFamilyEpochs.Add(FamilyEpoch);
			Require(Report.IsConserved(), TEXT("invalid-family-report"), TEXT("dynamic family counts must be conserved"));
			ReportUnknownCount += Report.UnknownDeliveries;
		}
		Require(Snapshot.UnknownDynamicTagCount == ReportUnknownCount, TEXT("invalid-family-report"),
			TEXT("unknown tag total must equal per-family reports, including zero when reports are empty"));
		Require(Snapshot.bSuccess, TEXT("not-success"), TEXT("published snapshot must be successful"));
		Require(IsSha256(Snapshot.InputDigest), TEXT("invalid-input-digest"), TEXT("input digest must be a SHA-256 value"));
		for (const FAutoBindSurfaceDiagnostic& Diagnostic : Snapshot.Diagnostics)
		{
			Require(IsPortableValue(Diagnostic.Code), TEXT("invalid-diagnostic"), TEXT("diagnostic code must be portable"));
			Require(!ContainsMachinePath(Diagnostic.Message) && !Diagnostic.Message.Contains(TEXT("\n")), TEXT("invalid-diagnostic"), TEXT("diagnostic message contains a machine path delimiter"));
		}
		return bValid;
	}

	bool FAutoBindSurfaceReportLedger::PublishSuccess(const FAutoBindSurfaceSnapshot& Snapshot)
	{
		TArray<FAutoBindSurfaceDiagnostic> Validation;
		if (!ValidateSurfaceSnapshot(Snapshot, &Validation))
		{
			Diagnostics.Append(Validation);
			return false;
		}
		if (const FAutoBindSurfaceSnapshot* Existing = LastSuccessful.Find(Snapshot.Module))
		{
			if (Existing->GenerationEpoch >= Snapshot.GenerationEpoch)
			{
				FAutoBindSurfaceDiagnostic Diagnostic;
				Diagnostic.Code = TEXT("stale-epoch");
				Diagnostic.Message = TEXT("older or equal success cannot replace latest snapshot");
				Diagnostics.Add(MoveTemp(Diagnostic));
				return false;
			}
		}
		LastSuccessful.Add(Snapshot.Module, Snapshot);
		return true;
	}

	bool FAutoBindSurfaceReportLedger::RecordFailure(const FAutoBindSurfaceSnapshot& Snapshot, FString Reason)
	{
		if (!IsPortableValue(Snapshot.Module) || !IsPortableValue(Snapshot.EngineProfile)
			|| !IsPortableValue(Snapshot.FrontendVersion) || Snapshot.GenerationEpoch == 0
			|| !IsSha256(Snapshot.InputDigest) || Reason.IsEmpty() || ContainsMachinePath(Reason)
			|| Reason.Contains(TEXT("\n")) || Reason.Contains(TEXT("\r")))
		{
			FAutoBindSurfaceDiagnostic Diagnostic;
			Diagnostic.Code = TEXT("invalid-failure");
			Diagnostic.Message = TEXT("failed generation requires portable module, profile, version, digest and reason");
			Diagnostics.Add(MoveTemp(Diagnostic));
			return false;
		}
		FAutoBindSurfaceSnapshot Failure = Snapshot;
		Failure.bSuccess = false;
		FAutoBindSurfaceDiagnostic FailureDiagnostic;
		FailureDiagnostic.Code = TEXT("generation-failed");
		FailureDiagnostic.Message = MoveTemp(Reason);
		Failure.Diagnostics.Add(MoveTemp(FailureDiagnostic));
		FailedEpochs.Add(MoveTemp(Failure));
		return true;
	}

	const FAutoBindSurfaceSnapshot* FAutoBindSurfaceReportLedger::FindLastSuccess(const FString& Module) const
	{
		return LastSuccessful.Find(Module);
	}

	void FAutoBindSurfaceReportLedger::ResetForTesting()
	{
		LastSuccessful.Empty();
		FailedEpochs.Empty();
		Diagnostics.Empty();
	}
}
