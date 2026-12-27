// Copyright Cuviss Studio. All Rights Reserved.
// SPDX-License-Identifier: MPL-2.0
// Reload diagnostics: per-item admission rejection reasons and reload summaries
// for Blueprint/script hot reload. Recording is game-thread only, lock-free and
// allocation-light; there are no background threads. Editor notifications are
// posted only when Slate is initialized, so headless and automation runs safely
// skip the UI and observe the published reports through the query surface.
#pragma once

#include "Containers/Array.h"
#include "Misc/DateTime.h"

namespace SoloASCoreExtensions::ReloadDiagnostics
{
// One structured rejection reason. ModuleName/Target may be empty when the
// failing check does not identify a single module or object.
struct FSReloadRejectionItem
{
	FString ModuleName;
	FString Target;
	FString Code;
	FString Reason;
};

// The latest published admission rejection. bPreSwap is true while the failure
// happened before any class swap, meaning the previous generation keeps running.
struct FSReloadAdmissionReport
{
	FDateTime Timestamp;
	FString UnitId;
	bool bPreSwap = true;
	TArray<FSReloadRejectionItem> Items;
};

// The latest published reload summary. Counts describe the committed reload;
// MigratedInstanceCount is zero when instances were not re-instanced.
struct FSReloadSummaryReport
{
	FDateTime Timestamp;
	int32 ModuleCount = 0;
	int32 ClassCount = 0;
	int32 BlueprintCount = 0;
	int32 MigratedInstanceCount = 0;
	bool bInPlace = false;
	FString Status;
};

// Admission collection. BeginAdmission starts collecting; RecordRejectionItem
// appends one structured reason; PublishAdmissionRejection publishes the latest
// rejection report (logging every item and, in an initialized editor, posting a
// non-blocking notification) and ends collection; EndAdmission ends collection
// without publishing. RecordRejectionItem without an active admission is a
// no-op. All calls are game-thread only.
void BeginAdmission(const FString& UnitId);
void RecordRejectionItem(const FString& ModuleName, const FString& Target, const FString& Code,
	const FString& Reason);
void PublishAdmissionRejection(const FString& Reason);
void EndAdmission();

// Publishes the latest reload summary as a structured log line and, in an
// initialized editor, a non-blocking notification. Game-thread only.
void RecordReloadSummary(const FSReloadSummaryReport& Summary);

// Read-only query surface for the latest published reports. Returns nullptr
// until the first event of each kind is published. Game-thread only.
const FSReloadAdmissionReport* GetLastAdmissionReport();
const FSReloadSummaryReport* GetLastReloadSummary();
}