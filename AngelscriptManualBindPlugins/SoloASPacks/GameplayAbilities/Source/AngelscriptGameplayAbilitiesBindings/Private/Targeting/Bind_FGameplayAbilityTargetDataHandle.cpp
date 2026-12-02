// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
//
// Migration notes:
//  - The origin force-bound FPredictionKey from this file too; that metadata
//    hook already lives in Bind_FGameplayAbilityActivationInfo.cpp (batch B5a)
//    and is not repeated here.
//  - FGameplayAbilityTargetData is USTRUCT() without BlueprintType, so it
//    needs the ForceAngelscriptBind metadata before the Runtime struct pass,
//    mirroring the origin legacy registration macro (same pattern as
//    Bind_UPhysicsSettings.cpp). FGameplayAbilityTargetData_SingleTargetHit and
//    FGameplayAbilityTargetDataHandle are USTRUCT(BlueprintType) and register
//    through the normal reflection pass.
//  - The two TRawPtr-mentioning declarations (8.2 GetHitResult, 8.18 Get) can
//    only resolve after the Foundation pointer pass, which runs inside the
//    Adapter's PreCompile callback after CallBinds. They register from
//    RegisterB5dTargetDataDeferred(), installed on the Adapter's
//    post-Foundation-pass callback list from the Late-order bind below (the
//    same timing reason Bind_FProperty uses a deferred half; self-registration
//    keeps this migration inside one translation unit, and CallBinds is
//    guaranteed game-thread even in monolithic builds where a module
//    static-init hook would fail the registrar's game-thread check).
//  - METHODPR_TRIVIAL casts in the origin dropped the trailing const on const
//    methods (the C-style cast compiled anyway); the exact const-qualified
//    member pointer form is used here, matching the legacy helper style.
//    AS-visible declarations stay byte-identical to the origin.

#include "CoreMinimal.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "AngelscriptInclude.h"
#include "AngelscriptManager.h"

#include "Abilities/GameplayAbilityTargetTypes.h"

#include "AngelscriptManualBindCoreAdapter.h"
#include "AngelscriptManualBindCoreFoundationPointers.h"
#include "AngelscriptManualBindCoreFoundationTypes.h"

DEFINE_LOG_CATEGORY_STATIC(LogBindFGameplayAbilityTargetData, Log, All);

namespace Foundation = AngelscriptAutoBind::Foundation;

namespace
{
	// Defined at the bottom of this file; installed on the Adapter's
	// post-Foundation-pass callback list from the Late-order bind below.
	void RegisterB5dTargetDataDeferred();
}

#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind ForceBoundUScriptStruct_FGameplayAbilityTargetData(static_cast<int32>(FAngelscriptBinds::EOrder::Early) - 1, []
{
	// Equivalent of the origin legacy registration macro(FGameplayAbilityTargetData).
	if (UScriptStruct* Struct = FGameplayAbilityTargetData::StaticStruct())
	{
		Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT(""));
	}
});
#endif

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGameplayAbilityTargetData(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1200, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGameplayAbilityTargetData");

	ThisBind.Method("bool HasHitResult() const", METHOD_TRIVIAL(FGameplayAbilityTargetData, HasHitResult));

	// 8.2 GetHitResult mentions TRawPtr in its declaration and registers from
	// the deferred pass at the bottom of this file.

	ThisBind.Method("bool HasOrigin() const", METHOD_TRIVIAL(FGameplayAbilityTargetData, HasOrigin));

	ThisBind.Method("FTransform GetOrigin() const", METHOD_TRIVIAL(FGameplayAbilityTargetData, GetOrigin));

	ThisBind.Method("bool HasEndPoint() const", METHOD_TRIVIAL(FGameplayAbilityTargetData, HasEndPoint));

	ThisBind.Method("FVector GetEndPoint() const", METHOD_TRIVIAL(FGameplayAbilityTargetData, GetEndPoint));

	ThisBind.Method("FTransform GetEndPointTransform() const", METHOD_TRIVIAL(FGameplayAbilityTargetData, GetEndPointTransform));

	ThisBind.Method("FString ToString() const", METHOD_TRIVIAL(FGameplayAbilityTargetData, ToString));

	ThisBind.Method("TArray<TWeakObjectPtr<AActor>> GetActors() const", METHOD_TRIVIAL(FGameplayAbilityTargetData, GetActors));

	ThisBind.Method("bool SetActors(TArray<TWeakObjectPtr<AActor>> NewActorArray)", METHODPR_TRIVIAL(bool, FGameplayAbilityTargetData, SetActors, (TArray<TWeakObjectPtr<AActor>> NewActorArray)));

	ThisBind.Method("TArray<FActiveGameplayEffectHandle> ApplyGameplayEffect(const UGameplayEffect& GameplayEffect, const FGameplayEffectContextHandle& InEffectContext, float32 Level, FPredictionKey PredictionKey)", METHODPR_TRIVIAL(TArray<FActiveGameplayEffectHandle>, FGameplayAbilityTargetData, ApplyGameplayEffect, (const UGameplayEffect* GameplayEffect, const FGameplayEffectContextHandle& InEffectContext, float Level, FPredictionKey PredictionKey)));

	ThisBind.Method("TArray<FActiveGameplayEffectHandle> ApplyGameplayEffectSpec(FGameplayEffectSpec& Spec, FPredictionKey PredictionKey)", METHODPR_TRIVIAL(TArray<FActiveGameplayEffectHandle>, FGameplayAbilityTargetData, ApplyGameplayEffectSpec, (FGameplayEffectSpec& Spec, FPredictionKey PredictionKey)));

	ThisBind.Method("void AddTargetDataToContext(FGameplayEffectContextHandle& Context, bool bIncludeActorArray) const", METHODPR_TRIVIAL(void, FGameplayAbilityTargetData, AddTargetDataToContext, (FGameplayEffectContextHandle& Context, bool bIncludeActorArray) const));
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGameplayAbilityTargetData_SingleTargetHit(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1300, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGameplayAbilityTargetData_SingleTargetHit");

	// HitResult and bHitReplaced carry no Blueprint/Edit flags, so the Runtime
	// struct-details pass skips them and these explicit binds do not collide.
	ThisBind.Property("FHitResult HitResult", &FGameplayAbilityTargetData_SingleTargetHit::HitResult);
	ThisBind.Property("bool bHitReplaced", &FGameplayAbilityTargetData_SingleTargetHit::bHitReplaced);

	ThisBind.Method("FGameplayAbilityTargetData& ToParent()", [](FGameplayAbilityTargetData_SingleTargetHit& ThisStruct) -> FGameplayAbilityTargetData&
	{
		return ThisStruct;
	});
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGameplayAbilityTargetDataHandle(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 3000, []
{
	// CallBinds runs on the game thread before the Adapter PreCompile pass, so
	// this is the earliest deterministic point where the deferred callback can
	// be installed (the registrar rejects non-game-thread callers).
	AngelscriptAutoBind::RegisterPostFoundationPassCallback(&RegisterB5dTargetDataDeferred);

	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGameplayAbilityTargetDataHandle");

	// UniqueId is a plain non-UPROPERTY member; the reflection pass never binds it.
	ThisBind.Property("uint8 UniqueId", &FGameplayAbilityTargetDataHandle::UniqueId);

	ThisBind.Method("void Clear()", [](FGameplayAbilityTargetDataHandle& Handle) { Handle.Clear(); });
	ThisBind.Method("int32 Num()", [](FGameplayAbilityTargetDataHandle& Handle) { return Handle.Num(); });
	ThisBind.Method("void Add(FGameplayAbilityTargetData& DataPtr)", [](FGameplayAbilityTargetDataHandle& Handle, FGameplayAbilityTargetData& DataPtr) { Handle.Add(&DataPtr); });
	ThisBind.Method("void Append(const FGameplayAbilityTargetDataHandle& OtherHandle)", [](FGameplayAbilityTargetDataHandle& Handle, const FGameplayAbilityTargetDataHandle& OtherHandle) { Handle.Append(OtherHandle); });
	ThisBind.Method("bool IsEqualTo(const FGameplayAbilityTargetDataHandle& Other)", [](FGameplayAbilityTargetDataHandle& Handle, const FGameplayAbilityTargetDataHandle& Other) { return Handle == Other; });
	ThisBind.Method("bool IsNotEqualTo(const FGameplayAbilityTargetDataHandle& Other)", [](FGameplayAbilityTargetDataHandle& Handle, const FGameplayAbilityTargetDataHandle& Other) { return Handle != Other; });

	ThisBind.Method("bool IsValid(int32 Index) const", METHODPR_TRIVIAL(bool, FGameplayAbilityTargetDataHandle, IsValid, (int32 Index) const));

	// 8.18 Get mentions TRawPtr in its declaration and registers from the
	// deferred pass at the bottom of this file.

	ThisBind.Method("bool opEquals(const FGameplayAbilityTargetDataHandle& Other) const", METHODPR_TRIVIAL(bool, FGameplayAbilityTargetDataHandle, operator==, (const FGameplayAbilityTargetDataHandle& Other) const));

	ThisBind.Method("bool opNotEquals(const FGameplayAbilityTargetDataHandle& Other) const", METHODPR_TRIVIAL(bool, FGameplayAbilityTargetDataHandle, operator!=, (const FGameplayAbilityTargetDataHandle& Other) const));
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FGAAddonBinds(static_cast<int32>(FAngelscriptBinds::EOrder::Late), []
{
	FAngelscriptBinds::FNamespace ns("SoloGA");
	// keep-with-fix: the origin used the original project FUNC() macro; an explicit
	// lambda keeps the same signature on the Runtime public surface.
	FAngelscriptBinds::BindGlobalFunction(
	  "FGameplayAbilityTargetDataHandle TakeOwnershipOfTargetData(const FGameplayAbilityTargetDataHandle& InData)",
		[](const FGameplayAbilityTargetDataHandle& InData) -> FGameplayAbilityTargetDataHandle
	{
		return FGameplayAbilityTargetDataHandle(MoveTemp(const_cast<FGameplayAbilityTargetDataHandle&>(InData)));
	});
	FAngelscriptBinds::SetPreviousBindArgumentDeterminesOutputType(0);
});

// ---------------------------------------------------------------------------
// Deferred half: declarations mentioning TRawPtr<...>. Registered after the
// Foundation pointer pass via the Adapter post-pass callback list.
// ---------------------------------------------------------------------------

namespace
{
	struct FB5dViewLeaseKey
	{
		const void* Address = nullptr;
		int32 TypeId = -1;

		bool operator==(const FB5dViewLeaseKey& Other) const
		{
			return Address == Other.Address && TypeId == Other.TypeId;
		}

		friend uint32 GetTypeHash(const FB5dViewLeaseKey& Key)
		{
			return HashCombine(PointerHash(Key.Address), static_cast<uint32>(Key.TypeId));
		}
	};

	/**
	 * Process-local view factory state, same model as the Bind_FProperty
	 * reflection views. Tokens are epoch-stamped and leases pin script-visible
	 * addresses; both are dropped whenever the Foundation runtime epoch changes.
	 * The minted views are non-owning: when the owning target data handle dies,
	 * outstanding views still point at the released native memory, so script
	 * code must not retain them past the owner's lifetime (origin semantics
	 * kept on purpose). Game thread only: every caller runs on a script call
	 * thunk.
	 */
	uint64 GB5dViewCacheEpoch = 0;
	TMap<FString, Foundation::FTypeToken> GB5dViewTokens;
	TMap<FB5dViewLeaseKey, Foundation::FPointerLeaseOwner> GB5dViewLeases;

	void EnsureB5dViewCacheEpoch()
	{
		const uint64 Epoch = Foundation::GetRuntimeEpoch();
		if (Epoch != GB5dViewCacheEpoch)
		{
			GB5dViewLeases.Empty();
			GB5dViewTokens.Empty();
			GB5dViewCacheEpoch = Epoch;
		}
	}

	Foundation::FTypeToken ResolveB5dViewToken(const TCHAR* TypeName)
	{
		if (const Foundation::FTypeToken* Cached = GB5dViewTokens.Find(TypeName))
		{
			return *Cached;
		}
		Foundation::FTypeSnapshot Snapshot;
		Foundation::FTypeToken Token;
		if (Foundation::ResolveTypeByDeclaration(TypeName, Snapshot))
		{
			Token = Snapshot.Token;
		}
		GB5dViewTokens.Add(TypeName, Token);
		return Token;
	}

	/**
	 * Mints a Foundation borrowed view of a target data related address. Null
	 * addresses become typed-null views; an invalid token (type missing or
	 * epoch not started) yields an empty view instead of a crash. The lease
	 * constructor erases to void; every target here is a non-UObject struct.
	 */
	Foundation::FScriptBorrowedPointer MakeB5dBorrowedView(const void* Address, const TCHAR* TypeName)
	{
		EnsureB5dViewCacheEpoch();
		const Foundation::FTypeToken Token = ResolveB5dViewToken(TypeName);
		Foundation::FScriptBorrowedPointer View;
		if (Address == nullptr || !Token.IsValid())
		{
			if (Token.IsValid())
			{
				Foundation::InitializeBorrowedPointer(View, Token);
			}
			return View;
		}
		const FB5dViewLeaseKey Key{Address, Token.TypeId};
		if (Foundation::FPointerLeaseOwner* Existing = GB5dViewLeases.Find(Key))
		{
			return Existing->Borrow();
		}
		Foundation::FPointerLeaseOwner& Owner = GB5dViewLeases.Add(Key,
			Foundation::FPointerLeaseOwner(const_cast<void*>(Address), Token));
		return Owner.Borrow();
	}

	/**
	 * Deferred half of this migration. Runs at most once per script engine
	 * instance, from the Adapter's post-Foundation-pass callback list; the
	 * callback stays installed and retries on the next PreCompile when the
	 * Foundation pass has not completed yet. Game thread only.
	 */
	void RegisterB5dTargetDataDeferred()
	{
		if (!IsInGameThread())
		{
			return;
		}
		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		if (Engine == nullptr)
		{
			return;
		}
		static const void* RegisteredEngine = nullptr;
		if (RegisteredEngine == Engine)
		{
			return;
		}
		if (Foundation::GetRuntimeEpoch() == 0 || Engine->GetTypeIdByDecl("TRawPtr<int>") < 0)
		{
			UE_LOG(LogBindFGameplayAbilityTargetData, Verbose,
				TEXT("B5d target data deferred pass skipped: Foundation pointer pass has not completed for this engine"));
			return;
		}
		if (Engine->GetTypeIdByDecl("TRawPtr<FHitResult>") < 0
			|| Engine->GetTypeIdByDecl("TRawPtr<FGameplayAbilityTargetData>") < 0)
		{
			UE_LOG(LogBindFGameplayAbilityTargetData, Verbose,
				TEXT("B5d target data deferred pass skipped: TRawPtr template validation rejected a target data subtype"));
			return;
		}

		{
			FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGameplayAbilityTargetData");

			ThisBind.Method("TRawPtr<FHitResult> GetHitResult() const", [](const FGameplayAbilityTargetData& ThisStruct) -> Foundation::FScriptBorrowedPointer
			{
				return MakeB5dBorrowedView(ThisStruct.GetHitResult(), TEXT("FHitResult"));
			});
			SCRIPT_BIND_DOCUMENTATION("it will return nullptr if there is not valid HitResult\n");
		}

		{
			FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGameplayAbilityTargetDataHandle");

			ThisBind.Method("TRawPtr<FGameplayAbilityTargetData> Get(int32 Index)", [](FGameplayAbilityTargetDataHandle& ThisStruct, int32 Index) -> Foundation::FScriptBorrowedPointer
			{
				return MakeB5dBorrowedView(ThisStruct.Get(Index), TEXT("FGameplayAbilityTargetData"));
			});
			SCRIPT_BIND_DOCUMENTATION("it will return nullptr if it is not valid by the index\n");
		}

		RegisteredEngine = Engine;
	}
}
