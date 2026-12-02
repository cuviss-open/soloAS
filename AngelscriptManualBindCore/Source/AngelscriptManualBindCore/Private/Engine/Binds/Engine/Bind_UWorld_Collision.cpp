// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// UWorld collision query family: synchronous line/sweep/overlap queries,
// component sweep/overlap, async trace requests, and async handle bookkeeping.
//
// keep-as-is: the origin registered all of the below as methods on UWorld;
// the Runtime ships the equivalent operations as global functions in the
// System / AsyncTrace namespaces (Bind_WorldCollision.cpp), so the two
// surfaces coexist without a registration conflict.
//
// keep-with-fix (async delegate lifetime): the origin stored the bridging
// native delegate in a TSharedPtr and handed the raw pointer to the engine,
// but nothing ever released that shared pointer, so every async request
// leaked one delegate. The UE-AS fork 5.7 engine copies the delegate into its
// trace/overlap datum at request time (WorldCollision.cpp assigns
// "Delegate = *InDelegate" inside the datum constructor), so a stack-local
// delegate is sufficient; the weak lambda still guards the script callback
// object's lifetime. This also matches the form the origin already used for
// the async overlap trio.

#include "Engine/Bind_UWorld_Collision.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "Engine/World.h"
#include "Engine/ActorInstanceHandle.h"
#include "Components/PrimitiveComponent.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FOverlapResult_Late(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FOverlapResult");

	// keep-as-is: the Runtime bind for FOverlapResult covers the accessors and
	// ItemIndex; these two raw members are the net-new surface of this file.
	ThisBind.Property("FActorInstanceHandle OverlapObjectHandle", &FOverlapResult::OverlapObjectHandle);
	ThisBind.Property("TWeakObjectPtr<UPrimitiveComponent> Component", &FOverlapResult::Component);
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FComponentQueryParams(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 999, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FComponentQueryParams");

	ThisBind.Method("FCollisionQueryParams& ToParent()", [](FComponentQueryParams& Self) -> FCollisionQueryParams&
	{
		return Self;
	});
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FTraceHandleWrapper(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 999, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FTraceHandleWrapper");

	ThisBind.Property("FTraceHandle TraceHandle", &FTraceHandleWrapper::TraceHandle);
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FOverlapDatumWrapper(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 999, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FOverlapDatumWrapper");

	ThisBind.Property("FOverlapDatum OverlapDatum", &FOverlapDatumWrapper::OverlapDatum);
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FTraceDatumWrapper(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 999, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FTraceDatumWrapper");

	ThisBind.Property("FTraceDatum TraceDatum", &FTraceDatumWrapper::TraceDatum);
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UWorld_Collision(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1000, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UWorld");

	ThisBind.Method("UNavigationSystemBase GetNavigationSystem()", [](UWorld* World)
	{
		return World->GetNavigationSystem();
	});

	// LINE TRACE
	ThisBind.Method(
		"bool LineTraceTestByChannel(const FVector& Start, const FVector& End, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const",
		METHODPR_TRIVIAL(bool, UWorld, LineTraceTestByChannel,
			(const FVector& Start, const FVector& End, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const
			));

	ThisBind.Method(
		"bool LineTraceTestByObjectType(const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, LineTraceTestByObjectType,
			(const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool LineTraceTestByProfile(const FVector& Start, const FVector& End, FName ProfileName, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, LineTraceTestByProfile,
			(const FVector& Start, const FVector& End, FName ProfileName, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool LineTraceSingleByChannel(FHitResult& OutHit, const FVector& Start, const FVector& End, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const",
		METHODPR_TRIVIAL(bool, UWorld, LineTraceSingleByChannel,
			(FHitResult& OutHit, const FVector& Start, const FVector& End, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const
			));

	ThisBind.Method(
		"bool LineTraceSingleByObjectType(FHitResult& OutHit, const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, LineTraceSingleByObjectType,
			(FHitResult& OutHit, const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool LineTraceSingleByProfile(FHitResult& OutHit, const FVector& Start, const FVector& End, FName ProfileName, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, LineTraceSingleByProfile,
			(FHitResult& OutHit, const FVector& Start, const FVector& End, FName ProfileName, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool LineTraceMultiByChannel(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const",
		METHODPR_TRIVIAL(bool, UWorld, LineTraceMultiByChannel,
			(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const
			));

	ThisBind.Method(
		"bool LineTraceMultiByObjectType(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, LineTraceMultiByObjectType,
			(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool LineTraceMultiByProfile(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, FName ProfileName, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, LineTraceMultiByProfile,
			(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, FName ProfileName, const FCollisionQueryParams& Params) const
			));

	// SWEEP
	ThisBind.Method(
		"bool SweepTestByChannel(const FVector& Start, const FVector& End, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const",
		METHODPR_TRIVIAL(bool, UWorld, SweepTestByChannel,
			(const FVector& Start, const FVector& End, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const
			));

	ThisBind.Method(
		"bool SweepTestByObjectType(const FVector& Start, const FVector& End, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, SweepTestByObjectType,
			(const FVector& Start, const FVector& End, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool SweepTestByProfile(const FVector& Start, const FVector& End, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, SweepTestByProfile,
			(const FVector& Start, const FVector& End, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool SweepSingleByChannel(FHitResult& OutHit, const FVector& Start, const FVector& End, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const",
		METHODPR_TRIVIAL(bool, UWorld, SweepSingleByChannel,
			(FHitResult& OutHit, const FVector& Start, const FVector& End, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const
			));

	ThisBind.Method(
		"bool SweepSingleByObjectType(FHitResult& OutHit, const FVector& Start, const FVector& End, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, SweepSingleByObjectType,
			(FHitResult& OutHit, const FVector& Start, const FVector& End, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool SweepSingleByProfile(FHitResult& OutHit, const FVector& Start, const FVector& End, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, SweepSingleByProfile,
			(FHitResult& OutHit, const FVector& Start, const FVector& End, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool SweepMultiByChannel(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const",
		METHODPR_TRIVIAL(bool, UWorld, SweepMultiByChannel,
			(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const
			));

	ThisBind.Method(
		"bool SweepMultiByObjectType(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, SweepMultiByObjectType,
			(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool SweepMultiByProfile(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, SweepMultiByProfile,
			(TArray<FHitResult>& OutHits, const FVector& Start, const FVector& End, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	// OVERLAP
	ThisBind.Method(
		"bool OverlapBlockingTestByChannel(const FVector& Pos, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const",
		METHODPR_TRIVIAL(bool, UWorld, OverlapBlockingTestByChannel,
			(const FVector& Pos, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const
			));

	ThisBind.Method(
		"bool OverlapAnyTestByChannel(const FVector& Pos, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const",
		METHODPR_TRIVIAL(bool, UWorld, OverlapAnyTestByChannel,
			(const FVector& Pos, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const
			));

	ThisBind.Method(
		"bool OverlapAnyTestByObjectType(const FVector& Pos, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, OverlapAnyTestByObjectType,
			(const FVector& Pos, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool OverlapBlockingTestByProfile(const FVector& Pos, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, OverlapBlockingTestByProfile,
			(const FVector& Pos, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool OverlapAnyTestByProfile(const FVector& Pos, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, OverlapAnyTestByProfile,
			(const FVector& Pos, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool OverlapMultiByChannel(TArray<FOverlapResult>& OutOverlaps, const FVector& Pos, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const",
		METHODPR_TRIVIAL(bool, UWorld, OverlapMultiByChannel,
			(TArray<FOverlapResult>& OutOverlaps, const FVector& Pos, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam) const
			));

	ThisBind.Method(
		"bool OverlapMultiByObjectType(TArray<FOverlapResult>& OutOverlaps, const FVector& Pos, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, OverlapMultiByObjectType,
			(TArray<FOverlapResult>& OutOverlaps, const FVector& Pos, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	ThisBind.Method(
		"bool OverlapMultiByProfile(TArray<FOverlapResult>& OutOverlaps, const FVector& Pos, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const",
		METHODPR_TRIVIAL(bool, UWorld, OverlapMultiByProfile,
			(TArray<FOverlapResult>& OutOverlaps, const FVector& Pos, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params) const
			));

	// COMPONENT SWEEP
	ThisBind.Method(
		"bool ComponentSweepMulti(TArray<FHitResult>& OutHits, UPrimitiveComponent PrimComp, const FVector& Start, const FVector& End, const FQuat& Rot, const FComponentQueryParams& Params) const",
		[](const UWorld* World, TArray<FHitResult>& OutHits, UPrimitiveComponent* PrimComp, const FVector& Start, const FVector& End, const FQuat& Rot, const FComponentQueryParams& Params)
		{
			return World->ComponentSweepMulti(OutHits, PrimComp, Start, End, Rot, Params);
		});

	ThisBind.Method(
		"bool ComponentSweepMultiByChannel(TArray<FHitResult>& OutHits, UPrimitiveComponent PrimComp, const FVector& Start, const FVector& End, const FQuat& Rot, ECollisionChannel TraceChannel, const FComponentQueryParams& Params) const",
		[](const UWorld* World, TArray<FHitResult>& OutHits, UPrimitiveComponent* PrimComp, const FVector& Start, const FVector& End, const FQuat& Rot, ECollisionChannel TraceChannel, const FComponentQueryParams& Params)
		{
			return World->ComponentSweepMultiByChannel(OutHits, PrimComp, Start, End, Rot, TraceChannel, Params);
		});

	// COMPONENT OVERLAP
	ThisBind.Method(
		"bool ComponentOverlapMulti(TArray<FOverlapResult>& OutOverlaps, const UPrimitiveComponent PrimComp, const FVector& Pos, const FQuat& Rot, const FComponentQueryParams& Params, const FCollisionObjectQueryParams& ObjectQueryParams) const",
		[](const UWorld* World, TArray<FOverlapResult>& OutOverlaps, const UPrimitiveComponent* PrimComp, const FVector& Pos, const FQuat& Rot, const FComponentQueryParams& Params, const FCollisionObjectQueryParams& ObjectQueryParams)
		{
			return World->ComponentOverlapMulti(OutOverlaps, PrimComp, Pos, Rot, Params, ObjectQueryParams);
		});

	ThisBind.Method(
		"bool ComponentOverlapMultiByChannel(TArray<FOverlapResult>& OutOverlaps, const UPrimitiveComponent PrimComp, const FVector& Pos, const FQuat& Rot, ECollisionChannel TraceChannel, const FComponentQueryParams& Params, const FCollisionObjectQueryParams& ObjectQueryParams) const",
		[](const UWorld* World, TArray<FOverlapResult>& OutOverlaps, const UPrimitiveComponent* PrimComp, const FVector& Pos, const FQuat& Rot, ECollisionChannel TraceChannel, const FComponentQueryParams& Params, const FCollisionObjectQueryParams& ObjectQueryParams)
		{
			return World->ComponentOverlapMultiByChannel(OutOverlaps, PrimComp, Pos, Rot, TraceChannel, Params, ObjectQueryParams);
		});

	// ASYNC TRACE
	ThisBind.Method(
		"FTraceHandle AsyncLineTraceByChannel(EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)",
		[](UWorld* World, EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)
		{
			const FTraceDelegate RealTraceDelegate = FTraceDelegate::CreateWeakLambda(InDelegate.GetUObject(),
				[InDelegate](const FTraceHandle& TraceHandle, FTraceDatum& TraceDatum)
				{
					InDelegate.ExecuteIfBound(TraceHandle, TraceDatum);
				});
			return World->AsyncLineTraceByChannel(InTraceType, Start, End, TraceChannel, Params, ResponseParam, &RealTraceDelegate, UserData);
		});

	ThisBind.Method(
		"FTraceHandle AsyncLineTraceByObjectType(EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionQueryParams& Params, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)",
		[](UWorld* World, EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionQueryParams& Params, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)
		{
			const FTraceDelegate RealTraceDelegate = FTraceDelegate::CreateWeakLambda(InDelegate.GetUObject(),
				[InDelegate](const FTraceHandle& TraceHandle, FTraceDatum& TraceDatum)
				{
					InDelegate.ExecuteIfBound(TraceHandle, TraceDatum);
				});
			return World->AsyncLineTraceByObjectType(InTraceType, Start, End, ObjectQueryParams, Params, &RealTraceDelegate, UserData);
		});

	ThisBind.Method(
		"FTraceHandle AsyncLineTraceByProfile(EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, FName ProfileName, const FCollisionQueryParams& Params, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)",
		[](UWorld* World, EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, FName ProfileName, const FCollisionQueryParams& Params, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)
		{
			const FTraceDelegate RealTraceDelegate = FTraceDelegate::CreateWeakLambda(InDelegate.GetUObject(),
				[InDelegate](const FTraceHandle& TraceHandle, FTraceDatum& TraceDatum)
				{
					InDelegate.ExecuteIfBound(TraceHandle, TraceDatum);
				});
			return World->AsyncLineTraceByProfile(InTraceType, Start, End, ProfileName, Params, &RealTraceDelegate, UserData);
		});

	ThisBind.Method(
		"FTraceHandle AsyncSweepByChannel(EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)",
		[](UWorld* World, EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)
		{
			const FTraceDelegate RealTraceDelegate = FTraceDelegate::CreateWeakLambda(InDelegate.GetUObject(),
				[InDelegate](const FTraceHandle& TraceHandle, FTraceDatum& TraceDatum)
				{
					InDelegate.ExecuteIfBound(TraceHandle, TraceDatum);
				});
			return World->AsyncSweepByChannel(InTraceType, Start, End, Rot, TraceChannel, CollisionShape, Params, ResponseParam, &RealTraceDelegate, UserData);
		});

	ThisBind.Method(
		"FTraceHandle AsyncSweepByObjectType(EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)",
		[](UWorld* World, EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)
		{
			const FTraceDelegate RealTraceDelegate = FTraceDelegate::CreateWeakLambda(InDelegate.GetUObject(),
				[InDelegate](const FTraceHandle& TraceHandle, FTraceDatum& TraceDatum)
				{
					InDelegate.ExecuteIfBound(TraceHandle, TraceDatum);
				});
			return World->AsyncSweepByObjectType(InTraceType, Start, End, Rot, ObjectQueryParams, CollisionShape, Params, &RealTraceDelegate, UserData);
		});

	ThisBind.Method(
		"FTraceHandle AsyncSweepByProfile(EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)",
		[](UWorld* World, EAsyncTraceType InTraceType, const FVector& Start, const FVector& End, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FTraceDelegate_Dynamic& InDelegate, uint32 UserData)
		{
			const FTraceDelegate RealTraceDelegate = FTraceDelegate::CreateWeakLambda(InDelegate.GetUObject(),
				[InDelegate](const FTraceHandle& TraceHandle, FTraceDatum& TraceDatum)
				{
					InDelegate.ExecuteIfBound(TraceHandle, TraceDatum);
				});
			return World->AsyncSweepByProfile(InTraceType, Start, End, Rot, ProfileName, CollisionShape, Params, &RealTraceDelegate, UserData);
		});

	// ASYNC OVERLAP
	ThisBind.Method(
		"FTraceHandle AsyncOverlapByChannel(const FVector& Pos, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam, const FOverlapDelegate_Dynamic& InDelegate, uint32 UserData)",
		[](UWorld* World, const FVector& Pos, const FQuat& Rot, ECollisionChannel TraceChannel, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FCollisionResponseParams& ResponseParam, const FOverlapDelegate_Dynamic& InDelegate, uint32 UserData)
		{
			const FOverlapDelegate RealDelegate = FOverlapDelegate::CreateWeakLambda(InDelegate.GetUObject(),
				[InDelegate](const FTraceHandle& TraceHandle, FOverlapDatum& OverlapDatum)
				{
					InDelegate.ExecuteIfBound(TraceHandle, OverlapDatum);
				});
			return World->AsyncOverlapByChannel(Pos, Rot, TraceChannel, CollisionShape, Params, ResponseParam, &RealDelegate, UserData);
		});

	ThisBind.Method(
		"FTraceHandle AsyncOverlapByObjectType(const FVector& Pos, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FOverlapDelegate_Dynamic& InDelegate, uint32 UserData)",
		[](UWorld* World, const FVector& Pos, const FQuat& Rot, const FCollisionObjectQueryParams& ObjectQueryParams, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FOverlapDelegate_Dynamic& InDelegate, uint32 UserData)
		{
			const FOverlapDelegate RealDelegate = FOverlapDelegate::CreateWeakLambda(InDelegate.GetUObject(),
				[InDelegate](const FTraceHandle& TraceHandle, FOverlapDatum& OverlapDatum)
				{
					InDelegate.ExecuteIfBound(TraceHandle, OverlapDatum);
				});
			return World->AsyncOverlapByObjectType(Pos, Rot, ObjectQueryParams, CollisionShape, Params, &RealDelegate, UserData);
		});

	ThisBind.Method(
		"FTraceHandle AsyncOverlapByProfile(const FVector& Pos, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FOverlapDelegate_Dynamic& InDelegate, uint32 UserData)",
		[](UWorld* World, const FVector& Pos, const FQuat& Rot, FName ProfileName, const FCollisionShape& CollisionShape, const FCollisionQueryParams& Params, const FOverlapDelegate_Dynamic& InDelegate, uint32 UserData)
		{
			const FOverlapDelegate RealDelegate = FOverlapDelegate::CreateWeakLambda(InDelegate.GetUObject(),
				[InDelegate](const FTraceHandle& TraceHandle, FOverlapDatum& OverlapDatum)
				{
					InDelegate.ExecuteIfBound(TraceHandle, OverlapDatum);
				});
			return World->AsyncOverlapByProfile(Pos, Rot, ProfileName, CollisionShape, Params, &RealDelegate, UserData);
		});

	// ASYNC HANDLE BOOKKEEPING
	ThisBind.Method(
		"bool QueryTraceData(const FTraceHandle& Handle, FTraceDatum& OutData)",
		METHODPR_TRIVIAL(bool, UWorld, QueryTraceData,
			(const FTraceHandle& Handle, FTraceDatum& OutData)
			));

	ThisBind.Method(
		"bool QueryOverlapData(const FTraceHandle& Handle, FOverlapDatum& OutData)",
		METHODPR_TRIVIAL(bool, UWorld, QueryOverlapData,
			(const FTraceHandle& Handle, FOverlapDatum& OutData)
			));

	ThisBind.Method(
		"bool IsTraceHandleValid(const FTraceHandle& Handle, bool bOverlapTrace)",
		METHODPR_TRIVIAL(bool, UWorld, IsTraceHandleValid,
			(const FTraceHandle& Handle, bool bOverlapTrace)
			));
});
