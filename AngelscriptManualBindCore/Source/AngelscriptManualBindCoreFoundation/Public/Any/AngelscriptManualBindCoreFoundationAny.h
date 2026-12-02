// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptManualBindCoreFoundationOperations.h"
#include "Misc/TVariant.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "UObject/StrongObjectPtr.h"
#include "AngelscriptManualBindCoreFoundationAny.generated.h"

namespace AngelscriptAutoBind::Foundation
{
	/**
	 * Inline weak-object alternative stored inside FAny's variant. Carries the
	 * declared class for safe GetObject checks and the low-32 capture epoch;
	 * bHasObject distinguishes an explicit null (typed-null) from an expiry.
	 */
	struct FAnyWeakObjectSlot
	{
		TWeakObjectPtr<UObject> Object;
		UClass* DeclaredClass = nullptr;
		uint32 Epoch = 0;
		uint32 bHasObject = 0;
	};

	/** Inline strong-object alternative; release routes through the Any object runtime. */
	struct FAnyStrongObjectSlot
	{
		TStrongObjectPtr<UObject> Object;
		UClass* DeclaredClass = nullptr;
		uint32 Epoch = 0;
		uint32 bHasObject = 0;
	};

	static_assert(sizeof(FAnyWeakObjectSlot) == 24, "FAny weak object slot must stay 24 bytes");
	static_assert(sizeof(FAnyStrongObjectSlot) == 24, "FAny strong object slot must stay 24 bytes");
}

/**
 * Erased, value-semantic storage for a non-UObject Angelscript value.
 *
 * The wrapper owns a 24-byte, 8-byte-aligned inline payload plus an integer
 * type identity (TypeId + low-32 epoch). Inline shapes are trivially
 * constructible and destructible, so copying is a guarded byte copy and no
 * per-value heap state exists.
 */
USTRUCT(BlueprintType)
struct ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FAnyBuffer
{
	GENERATED_BODY()

	static constexpr int32 InlineCapacity = 24;

	FAnyBuffer() = default;
	FAnyBuffer(const FAnyBuffer& Other);
	FAnyBuffer(FAnyBuffer&& Other) noexcept;
	FAnyBuffer& operator=(const FAnyBuffer& Other);
	FAnyBuffer& operator=(FAnyBuffer&& Other) noexcept;
	~FAnyBuffer();

	static FAnyBuffer MakeDefault(const AngelscriptAutoBind::Foundation::FTypeToken& Token);
	static FAnyBuffer MakeCopy(
		const AngelscriptAutoBind::Foundation::FTypeToken& Token,
		const void* Source);

	bool IsValid() const;
	bool IsCurrent() const;
	bool IsType(const AngelscriptAutoBind::Foundation::FTypeToken& Token) const;
	AngelscriptAutoBind::Foundation::FTypeToken GetTypeToken() const;
	bool Assign(const FAnyBuffer& Other);
	void Reset();

	/** Token-plus-storage channel used by the ordinary wildcard ABI. */
	bool SetValue(
		const AngelscriptAutoBind::Foundation::FTypeToken& Token,
		const void* Source);
	bool GetValue(
		const AngelscriptAutoBind::Foundation::FTypeToken& Token,
		void* Destination) const;

	/** Exact typed proof surface retained for primitive smoke tests. */
	bool SetInt(int32 Value);
	bool GetInt(int32& OutValue) const;
	bool EqualsByValue(const FAnyBuffer& Other) const;

#if WITH_DEV_AUTOMATION_TESTS
	/** Invalidates only this value's captured epoch; it never changes Runtime state. */
	void InvalidateForTest();
	const void* GetInlinePayloadAddressForTest() const { return InlineStorage; }
#endif

private:
	alignas(8) uint8 InlineStorage[24] = {};
	int32 TypeId = -1;
	uint32 Epoch = 0;

};

/**
 * Erased shared ownership for a non-UObject Angelscript value. Copies share
 * one control block; the value destructor rides the owner's deleter, which
 * pins the engine-lifetime operation cache entry for its TypeId.
 */
USTRUCT(BlueprintType)
struct ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FSharedPtrAny
{
	GENERATED_BODY()

	FSharedPtrAny() = default;
	FSharedPtrAny(const FSharedPtrAny& Other);
	FSharedPtrAny(FSharedPtrAny&& Other) noexcept;
	FSharedPtrAny& operator=(const FSharedPtrAny& Other);
	FSharedPtrAny& operator=(FSharedPtrAny&& Other) noexcept;
	~FSharedPtrAny();

	static FSharedPtrAny MakeDefault(const AngelscriptAutoBind::Foundation::FTypeToken& Token);
	static FSharedPtrAny MakeCopy(
		const AngelscriptAutoBind::Foundation::FTypeToken& Token,
		const void* Source);

	bool IsValid() const;
	bool IsCurrent() const;
	bool IsType(const AngelscriptAutoBind::Foundation::FTypeToken& Token) const;
	AngelscriptAutoBind::Foundation::FTypeToken GetTypeToken() const;
	bool Assign(const FSharedPtrAny& Other);
	void Reset();
	int32 GetRefCount() const;

	/** Token-plus-storage channel used by the ordinary wildcard ABI. */
	bool SetValue(
		const AngelscriptAutoBind::Foundation::FTypeToken& Token,
		const void* Source);
	bool GetValue(
		const AngelscriptAutoBind::Foundation::FTypeToken& Token,
		void* Destination) const;

	/** Exact typed proof surfaces used by the first concrete registration. */
	bool SetInt(int32 Value);
	bool GetInt(int32& OutValue) const;
	bool SetString(const FString& Value);
	bool GetString(FString& OutValue) const;
	bool EqualsByValue(const FSharedPtrAny& Other) const;
	bool EqualsByReference(const FSharedPtrAny& Other) const;

#if WITH_DEV_AUTOMATION_TESTS
	/** Invalidates only this value's captured epoch; it never changes Runtime state. */
	void InvalidateForTest();
#endif

private:
	TSharedPtr<void, ESPMode::ThreadSafe> Owner;
	int32 TypeId = -1;
	uint32 Epoch = 0;

};

static_assert(FAnyBuffer::InlineCapacity == 24, "FAnyBuffer must retain a 24-byte inline payload");
static_assert(sizeof(FAnyBuffer) == 32, "FAnyBuffer must stay inline payload plus integer identity");
static_assert(alignof(FAnyBuffer) == 8, "FAnyBuffer must retain 8-byte alignment");
static_assert(sizeof(FSharedPtrAny) == 24, "FSharedPtrAny must stay owner plus integer identity");
static_assert(alignof(FSharedPtrAny) == 8, "FSharedPtrAny must retain 8-byte alignment");

UENUM(BlueprintType)
enum class EFAnyMode : uint8
{
	None,
	Buffer,
	SharedPtr,
	WeakObject,
	StrongObject,
};

/**
 * A single erased value with explicit storage mode and captured type identity.
 * UObject modes are game-thread-only; StrongObject is opt-in and is never exposed
 * as a TStrongObjectPtr script formal type.
 */
USTRUCT(BlueprintType)
struct ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FAny
{
	GENERATED_BODY()

	FAny() = default;
	FAny(const FAny& Other);
	FAny(FAny&& Other) noexcept;
	FAny& operator=(const FAny& Other);
	FAny& operator=(FAny&& Other) noexcept;
	~FAny();

	EFAnyMode GetMode() const;
	bool IsValid() const;
	bool IsCurrent() const;
	bool IsTypedNull() const;
	AngelscriptAutoBind::Foundation::FTypeToken GetTypeToken() const;
	bool Assign(const FAny& Other);
	void Reset();

	/** Selects Buffer/SharedPtr for non-UObject values and WeakObject for UObject values. */
	bool SetValue(const AngelscriptAutoBind::Foundation::FTypeToken& Token, const void* Source);
	bool GetValue(const AngelscriptAutoBind::Foundation::FTypeToken& Token, void* Destination) const;

	/** Explicit UObject ownership modes. A null Object preserves typed-null state. */
	bool SetWeakObject(const AngelscriptAutoBind::Foundation::FTypeToken& Token, UClass* DeclaredClass, UObject* Object);
	bool SetStrongObject(const AngelscriptAutoBind::Foundation::FTypeToken& Token, UClass* DeclaredClass, UObject* Object);
	bool GetObject(const AngelscriptAutoBind::Foundation::FTypeToken& Token, UObject*& OutObject) const;
	bool IsObjectOfClass(const UClass* QueryClass) const;

	bool SetInt(int32 Value);
	bool GetInt(int32& OutValue) const;
	bool SetString(const FString& Value);
	bool GetString(FString& OutValue) const;

#if WITH_DEV_AUTOMATION_TESTS
	void InvalidateForTest();
	static void SetObjectRuntimeSealedForTest(bool bSealed);
	static void DrainObjectReleasesForTest();
	static int32 GetLiveStrongRefsForTest();
	static int32 GetPendingStrongReleasesForTest();
	static int32 GetLiveObjectStatesForTest();
	static int32 GetActiveReleaseProducersForTest();
	static int32 GetQuarantineStrongReleasesForTest();
	static bool IsObjectRuntimeQuiescentForTest();
	static bool CanShutdownObjectRuntimeForTest();
	static void SetForcePrimaryEnqueueFailureForTest(bool bForceFailure);
	static void ClearObjectReleaseFailureForTest();
	static void SetReinstancingForTest(bool bInReinstancing);
#endif

private:
	/** Mode order must match EFAnyMode: None, Buffer, SharedPtr, WeakObject, StrongObject. */
	TVariant<
		FEmptyVariantState,
		FAnyBuffer,
		FSharedPtrAny,
		AngelscriptAutoBind::Foundation::FAnyWeakObjectSlot,
		AngelscriptAutoBind::Foundation::FAnyStrongObjectSlot> Value;

	/** Extracts and routes any strong owner through the object runtime; ends object accounting. */
	void ReleaseObjectStorage();
	const AngelscriptAutoBind::Foundation::FAnyWeakObjectSlot* GetWeakSlot() const;
	const AngelscriptAutoBind::Foundation::FAnyStrongObjectSlot* GetStrongSlot() const;
	UObject* ResolveObject() const;
	bool IsObjectModeCurrent() const;
};

static_assert(sizeof(FAny) <= 48, "FAny must stay a single variant over 32-byte alternatives");
