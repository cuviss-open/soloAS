// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once
#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

namespace AngelscriptAutoBind
{
	struct FAutoBindTargetEntry;
	struct FAutoBindTargetRegistryState;

	/** Game-thread owner of one object/target/epoch registration. */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindTargetRegistration final
	{
	public:
		FAutoBindTargetRegistration() = default;
		~FAutoBindTargetRegistration();
		FAutoBindTargetRegistration(FAutoBindTargetRegistration&& Other);
		FAutoBindTargetRegistration& operator=(FAutoBindTargetRegistration&& Other);
		FAutoBindTargetRegistration(const FAutoBindTargetRegistration&) = delete;
		FAutoBindTargetRegistration& operator=(const FAutoBindTargetRegistration&) = delete;
		/** Stops admission immediately; false means an existing call must still drain. */
		bool Stop();
		bool IsDrained() const;
		bool IsAccepting(uint64 Epoch) const;
	private:
		friend class FAutoBindTargetRegistry;
		friend class FAutoBindTargetCall;
		TSharedPtr<FAutoBindTargetEntry> Entry;
	};

	/** Each emitted target owns its own table; no script function handles are stored. */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindTargetRegistry final
	{
	public:
		FAutoBindTargetRegistry();
		~FAutoBindTargetRegistry();
		FAutoBindTargetRegistry(const FAutoBindTargetRegistry&) = delete;
		FAutoBindTargetRegistry& operator=(const FAutoBindTargetRegistry&) = delete;
		FAutoBindTargetRegistration Register(UObject* Object, uint64 Epoch);
		bool StopAll();
	private:
		TSharedPtr<FAutoBindTargetRegistryState> State;
	};

	/** Keeps admitted work and its UObject alive until the outermost call returns. */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindTargetCall final
	{
	public:
		FAutoBindTargetCall(const FAutoBindTargetRegistration& Registration, uint64 Epoch);
		~FAutoBindTargetCall();
		FAutoBindTargetCall(const FAutoBindTargetCall&) = delete;
		FAutoBindTargetCall& operator=(const FAutoBindTargetCall&) = delete;
		bool IsEntered() const { return Entry.IsValid(); }
	private:
		TSharedPtr<FAutoBindTargetEntry> Entry;
		TSharedPtr<FAutoBindTargetRegistryState> RegistryPin;
		TStrongObjectPtr<UObject> ObjectPin;
	};

	/** Seals all emitted target tables at the existing Core reload/shutdown boundary. */
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool StopGeneratedTargetRegistrations();
#if WITH_DEV_AUTOMATION_TESTS
	TFunction<void()> PreserveGeneratedTargetRegistrationsForTesting();
#endif
}
