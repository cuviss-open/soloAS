// Copyright Cuviss Studio. All Rights Reserved.
// SPDX-License-Identifier: MPL-2.0
#include "Core/ReloadDiagnostics.h"
#include "CoreGlobals.h"
#include "Logging/LogCategory.h"
#include "Logging/LogMacros.h"

#if WITH_EDITOR
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#endif

namespace SoloASCoreExtensions::ReloadDiagnostics
{
namespace
{
FSReloadAdmissionReport GLastAdmissionReport;
bool bHasAdmissionReport = false;
FSReloadSummaryReport GLastSummaryReport;
bool bHasSummaryReport = false;

FString GActiveUnitId;
TArray<FSReloadRejectionItem> GActiveItems;
bool bAdmissionActive = false;

// Non-blocking editor notification; skipped when Slate is not initialized
// (headless, commandlet and automation runs), matching the established
// RejectStructureEdit notification paradigm.
void PublishNotification(const FString& Body)
{
#if WITH_EDITOR
	if (FSlateApplication::IsInitialized())
	{
		FNotificationInfo Info(FText::FromString(Body));
		Info.ExpireDuration = 8.0f;
		FSlateNotificationManager::Get().AddNotification(Info);
	}
#else
	(void)Body;
#endif
}
}

void BeginAdmission(const FString& UnitId)
{
	GActiveUnitId = UnitId;
	GActiveItems.Reset();
	bAdmissionActive = true;
}

void RecordRejectionItem(const FString& ModuleName, const FString& Target, const FString& Code,
	const FString& Reason)
{
	if (!bAdmissionActive) return;
	GActiveItems.Add(FSReloadRejectionItem{ModuleName, Target, Code, Reason});
}

void PublishAdmissionRejection(const FString& Reason)
{
	if (!bAdmissionActive)
	{
		// Tolerate a publish without an explicit BeginAdmission by starting an
		// implicit, empty-unit collection instead of dropping the evidence.
		GActiveUnitId.Reset();
		GActiveItems.Reset();
		bAdmissionActive = true;
	}
	if (GActiveItems.IsEmpty() && !Reason.IsEmpty())
		GActiveItems.Add(FSReloadRejectionItem{FString(), FString(), TEXT("AdmissionRejected"), Reason});
	FSReloadAdmissionReport Report;
	Report.Timestamp = FDateTime::Now();
	Report.UnitId = GActiveUnitId;
	Report.bPreSwap = true;
	Report.Items = GActiveItems;
	GActiveUnitId.Reset();
	GActiveItems.Reset();
	bAdmissionActive = false;
	GLastAdmissionReport = MoveTemp(Report);
	bHasAdmissionReport = true;
	const FSReloadAdmissionReport& Published = GLastAdmissionReport;
	UE_LOG(LogTemp, Warning, TEXT("CE-RELOAD-ADMISSION-REJECTED: unit=%s pre_swap=%d items=%d "
		"the previous generation keeps running; no class or instance was replaced."),
		*Published.UnitId, Published.bPreSwap ? 1 : 0, Published.Items.Num());
	FString Body = FString::Printf(TEXT("Blueprint/script reload was rejected (%d item(s)). "
		"The previous generation keeps running."), Published.Items.Num());
	for (const FSReloadRejectionItem& Item : Published.Items)
	{
		UE_LOG(LogTemp, Warning, TEXT("CE-RELOAD-REJECT-ITEM: code=%s module=%s target=%s reason=%s"),
			*Item.Code, *Item.ModuleName, *Item.Target, *Item.Reason);
		Body += FString::Printf(TEXT("\n[%s] %s: %s"), *Item.Code, *Item.Target, *Item.Reason);
	}
	PublishNotification(Body);
}

void EndAdmission()
{
	GActiveUnitId.Reset();
	GActiveItems.Reset();
	bAdmissionActive = false;
}

void RecordReloadSummary(const FSReloadSummaryReport& Summary)
{
	GLastSummaryReport = Summary;
	GLastSummaryReport.Timestamp = FDateTime::Now();
	bHasSummaryReport = true;
	UE_LOG(LogTemp, Log, TEXT("CE-RELOAD-SUMMARY: modules=%d classes=%d blueprints=%d migrated=%d "
		"in_place=%d status=%s"), Summary.ModuleCount, Summary.ClassCount, Summary.BlueprintCount,
		Summary.MigratedInstanceCount, Summary.bInPlace ? 1 : 0, *Summary.Status);
	PublishNotification(FString::Printf(TEXT("Reload summary: %d module(s), %d class(es), %d blueprint(s), "
		"%d migrated instance(s). Status: %s"), Summary.ModuleCount, Summary.ClassCount,
		Summary.BlueprintCount, Summary.MigratedInstanceCount, *Summary.Status));
}

const FSReloadAdmissionReport* GetLastAdmissionReport()
{
	return bHasAdmissionReport ? &GLastAdmissionReport : nullptr;
}

const FSReloadSummaryReport* GetLastReloadSummary()
{
	return bHasSummaryReport ? &GLastSummaryReport : nullptr;
}
}