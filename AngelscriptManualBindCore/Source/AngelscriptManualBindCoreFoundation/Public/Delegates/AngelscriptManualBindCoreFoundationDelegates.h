// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptManualBindCoreFoundationTypes.h"
#include "Delegates/Delegate.h"
#include "Async/Async.h"
#include <tuple>
#include <atomic>
#include "Delegates/DelegateCombinations.h"
#include "UObject/WeakObjectPtr.h"

#include <type_traits>
#include <utility>

namespace AngelscriptAutoBind::Foundation
{
	/** Identity of one listener within one native delegate value. */
	struct FNativeDelegateHandle
	{
		uint64 Lease = 0;
		uint64 Item = 0;
	};
	/**
	 * Reports a stable native-delegate diagnostic without exposing Runtime or
	 * SDK objects through the public Foundation API.
	 */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void ReportNativeDelegateError(const ANSICHAR* Message);

	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API uint64 AllocateNativeDelegateIdentity();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API uint64 GetNativeDelegateCaptureGeneration();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ValidateNativeDelegateFunction(
		UObject* Object, FName Function, int32 IntegerArguments, bool bIntegerReturn);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void ReportNativeDelegateWarning(const TCHAR* Message);

	/**
	 * Common value state for Foundation native delegates. Generated bindings can
	 * alias this with their concrete UE delegate typedef rather than duplicating
	 * epoch and copy policy.
	 *
	 * C++ BindLambda/AddLambda retain their normal native callable contract.
	 * Script callbacks use checked weak UFunction targets.
	 */
	template<typename StorageType>
	class TNativeDelegateValueState
	{
	public:
		TNativeDelegateValueState()
			: CapturedEpoch(GetRuntimeEpoch())
		{
		}

		TNativeDelegateValueState(const TNativeDelegateValueState& Other)
			: ScriptHandles(Other.ScriptHandles), bHasCppLambda(Other.bHasCppLambda),
			  Storage(Other.Storage), CapturedEpoch(Other.CapturedEpoch)
		{
		}

		TNativeDelegateValueState& operator=(const TNativeDelegateValueState& Other)
		{
			if (this != &Other && IsCurrent() && Other.IsCurrent())
			{
				Storage = Other.Storage;
				ScriptHandles = Other.ScriptHandles;
				bHasCppLambda = Other.bHasCppLambda;
				Identity = AllocateNativeDelegateIdentity();
				CapturedEpoch = Other.CapturedEpoch;
			}
			return *this;
		}

		bool IsCurrent() const
		{
			return CapturedEpoch != 0 && IsInGameThread()
				&& GetRuntimeEpoch() == CapturedEpoch;
		}

		bool IsBound() const
		{
			if (!IsCurrent() || !Storage.IsBound()) return false;
			if (bHasCppLambda) return true;
			for (const auto& Item : ScriptHandles) if (Item.Value.IsLive()) return true;
			return false;
		}

#if WITH_DEV_AUTOMATION_TESTS
		/** Test-only seam for invalidating one value without replacing the Runtime engine. */
		void SetCapturedEpochForTest(uint64 Epoch)
		{
			CapturedEpoch = Epoch;
		}
#endif

	protected:
		StorageType& GetStorage() { return Storage; }
		const StorageType& GetStorage() const { return Storage; }

		void ReportStale(const ANSICHAR* Operation) const
		{
			if (!bReportedStale.exchange(true))
				ReportNativeDelegateWarning(ANSI_TO_TCHAR(Operation));
		}

		struct FScriptBinding
		{
			FDelegateHandle Native;
			TWeakObjectPtr<UObject> Target;
			uint64 CaptureGeneration = 0;
			bool IsLive() const
			{
				return Target.IsValid() && (CaptureGeneration == 0
					|| CaptureGeneration == GetNativeDelegateCaptureGeneration());
			}
		};

		void ReportInactiveBindings() const
		{
			if (!ScriptHandles.IsEmpty())
				ReportStale("Native delegate invocation ignored an expired UFunction target");
		}

		FNativeDelegateHandle TrackHandle(FDelegateHandle Handle, UObject* Target, uint64 Generation = 0)
		{
			FNativeDelegateHandle Result;
			if (Handle.IsValid())
			{
				Result.Lease = Identity;
				Result.Item = AllocateNativeDelegateIdentity();
				ScriptHandles.Add(Result.Item, FScriptBinding{Handle, TWeakObjectPtr<UObject>(Target), Generation});
			}
			return Result;
		}

		bool ResolveHandle(const FNativeDelegateHandle& Handle, FDelegateHandle& Out)
		{
			if (IsCurrent() && Handle.Lease == Identity)
			{
				if (const auto* Found = ScriptHandles.Find(Handle.Item); Found && Found->IsLive())
				{
					Out = Found->Native;
					ScriptHandles.Remove(Handle.Item);
					return true;
				}
			}
			if (!bReportedInvalidHandle)
			{
				bReportedInvalidHandle = true;
				ReportNativeDelegateWarning(TEXT("Native delegate ignored a stale or mismatched delegate handle"));
			}
			return false;
		}

		uint64 Identity = AllocateNativeDelegateIdentity();
		TMap<uint64, FScriptBinding> ScriptHandles;
		bool bHasCppLambda = false;
		bool bReportedInvalidHandle = false;
		mutable std::atomic<bool> bReportedOffThread{false};
		mutable std::atomic<bool> bReportedStale{false};
		StorageType Storage;
		uint64 CapturedEpoch = 0;
	};

	template<typename StorageType>
	class TNativeSingleDelegateValue;

	template<typename... ParamTypes, typename UserPolicy>
	class TNativeSingleDelegateValue<TDelegate<void(ParamTypes...), UserPolicy>>
		: public TNativeDelegateValueState<TDelegate<void(ParamTypes...), UserPolicy>>
	{
		using FSuper = TNativeDelegateValueState<TDelegate<void(ParamTypes...), UserPolicy>>;

	public:
		using FSuper::FSuper;
		using FSuper::IsBound;
		using FSuper::IsCurrent;
#if WITH_DEV_AUTOMATION_TESTS
		using FSuper::SetCapturedEpochForTest;
#endif

		template<typename CallableType>
		bool BindLambda(CallableType&& Callable)
		{
			if (!IsCurrent())
			{
				return false;
			}
			this->ScriptHandles.Reset();
			this->bHasCppLambda = true;
			this->GetStorage().BindLambda(Forward<CallableType>(Callable));
			return true;
		}


		template<typename CallableType>
		FNativeDelegateHandle BindOwnedLambda(UObject* Object, CallableType&& Callable)
		{
			if (!IsCurrent()) return {};
			this->ScriptHandles.Reset();
			this->bHasCppLambda = false;
			this->GetStorage().BindLambda(Forward<CallableType>(Callable));
			return this->TrackHandle(this->GetStorage().GetHandle(), Object, GetNativeDelegateCaptureGeneration());
		}


		FNativeDelegateHandle BindUFunction(UObject* Object, FName Function)
		{
			static_assert((std::is_same_v<ParamTypes, int32> && ...), "Native UFunction adapter requires a verified signature");
			if (!IsCurrent() || !ValidateNativeDelegateFunction(Object, Function, sizeof...(ParamTypes), false)) return {};
			this->ScriptHandles.Reset();
			this->bHasCppLambda = false;
			this->GetStorage().BindUFunction(Object, Function);
			return this->TrackHandle(this->GetStorage().GetHandle(), Object);
		}

		void Remove(const FNativeDelegateHandle& Handle)
		{
			FDelegateHandle Native;
			if (this->ResolveHandle(Handle, Native)) Unbind();
		}

		void Unbind()
		{
			if (IsInGameThread())
			{
				this->GetStorage().Unbind();
				this->ScriptHandles.Reset();
				this->bHasCppLambda = false;
			}
		}

		bool TryExecute(ParamTypes... Params) const
		{
			if (!IsCurrent())
			{
				this->ReportStale("Native delegate invocation rejected a stale or off-thread value");
				return false;
			}
			if (!IsBound())
			{
				this->ReportInactiveBindings();
				return false;
			}
			this->GetStorage().Execute(Forward<ParamTypes>(Params)...);
			return true;
		}

		bool ExecuteIfBound(ParamTypes... Params) const
		{
			if (!IsInGameThread())
			{
				if (!this->Storage.IsBound()) return false;
				Execute(Forward<ParamTypes>(Params)...);
				return true;
			}
			return TryExecute(Forward<ParamTypes>(Params)...);
		}

		void Execute(ParamTypes... Params) const
		{
			if (!IsInGameThread())
			{
				auto Snapshot = this->Storage;
				const uint64 Epoch = this->CapturedEpoch;
				AsyncTask(ENamedThreads::GameThread, [Snapshot = MoveTemp(Snapshot), Arguments = std::make_tuple(Params...), Epoch]() mutable
				{
					if (GetRuntimeEpoch() == Epoch)
						std::apply([&](auto&&... Values) { Snapshot.ExecuteIfBound(Values...); }, Arguments);
				});
				return;
			}
			if (!IsCurrent())
			{
				this->ReportStale("Foundation native delegate Execute rejected a stale or off-thread value");
				return;
			}
			if (!TryExecute(Forward<ParamTypes>(Params)...) && this->ScriptHandles.IsEmpty())
			{
				this->ReportStale("Foundation native delegate Execute called while unbound");
			}
		}
	};

	template<typename ReturnType, typename... ParamTypes, typename UserPolicy>
	class TNativeSingleDelegateValue<TDelegate<ReturnType(ParamTypes...), UserPolicy>>
		: public TNativeDelegateValueState<TDelegate<ReturnType(ParamTypes...), UserPolicy>>
	{
		static_assert(!std::is_void_v<ReturnType>, "The non-void delegate specialization cannot use void");
		using FSuper = TNativeDelegateValueState<TDelegate<ReturnType(ParamTypes...), UserPolicy>>;

	public:
		using FSuper::FSuper;
		using FSuper::IsBound;
		using FSuper::IsCurrent;
#if WITH_DEV_AUTOMATION_TESTS
		using FSuper::SetCapturedEpochForTest;
#endif

		template<typename CallableType>
		bool BindLambda(CallableType&& Callable)
		{
			if (!IsCurrent())
			{
				return false;
			}
			this->ScriptHandles.Reset();
			this->bHasCppLambda = true;
			this->GetStorage().BindLambda(Forward<CallableType>(Callable));
			return true;
		}


		template<typename CallableType>
		FNativeDelegateHandle BindOwnedLambda(UObject* Object, CallableType&& Callable)
		{
			if (!IsCurrent()) return {};
			this->ScriptHandles.Reset();
			this->bHasCppLambda = false;
			this->GetStorage().BindLambda(Forward<CallableType>(Callable));
			return this->TrackHandle(this->GetStorage().GetHandle(), Object, GetNativeDelegateCaptureGeneration());
		}


		FNativeDelegateHandle BindUFunction(UObject* Object, FName Function)
		{
			static_assert((std::is_same_v<ParamTypes, int32> && ...), "Native UFunction adapter requires a verified signature");
			static_assert(std::is_same_v<ReturnType, int32>, "Native UFunction return requires a verified signature");
			if (!IsCurrent() || !ValidateNativeDelegateFunction(Object, Function, sizeof...(ParamTypes), true)) return {};
			this->ScriptHandles.Reset();
			this->bHasCppLambda = false;
			this->GetStorage().BindUFunction(Object, Function);
			return this->TrackHandle(this->GetStorage().GetHandle(), Object);
		}

		void Remove(const FNativeDelegateHandle& Handle)
		{
			FDelegateHandle Native;
			if (this->ResolveHandle(Handle, Native)) Unbind();
		}

		void Unbind()
		{
			if (IsInGameThread())
			{
				this->GetStorage().Unbind();
				this->ScriptHandles.Reset();
				this->bHasCppLambda = false;
			}
		}

		ReturnType Execute(ParamTypes... Params) const
		{
			if (!IsInGameThread())
			{
				if (!this->bReportedOffThread.exchange(true))
					ReportNativeDelegateWarning(TEXT("Native return delegate rejected off-thread Execute; script was not scheduled"));
				return ReturnType{};
			}
			if (!IsCurrent())
			{
				this->ReportStale("Foundation native delegate Execute rejected a stale or off-thread value");
				return ReturnType{};
			}
			if (!IsBound())
			{
				this->ReportInactiveBindings();
				if (this->ScriptHandles.IsEmpty()) this->ReportStale("Foundation native delegate Execute called while unbound");
				return ReturnType{};
			}
			return this->GetStorage().Execute(Forward<ParamTypes>(Params)...);
		}

		bool TryExecute(ParamTypes... Params, ReturnType& OutResult) const
		{
			if (!IsCurrent())
			{
				this->ReportStale("Native delegate invocation rejected a stale or off-thread value");
				return false;
			}
			if (!IsBound())
			{
				this->ReportInactiveBindings();
				return false;
			}
			OutResult = this->GetStorage().Execute(Forward<ParamTypes>(Params)...);
			return true;
		}

		bool ExecuteIfBound(ParamTypes... Params, ReturnType& OutResult) const
		{
			return TryExecute(Forward<ParamTypes>(Params)..., OutResult);
		}
	};

	template<typename StorageType>
	class TNativeMulticastDelegateValue;

	template<typename... ParamTypes, typename UserPolicy>
	class TNativeMulticastDelegateValue<TMulticastDelegate<void(ParamTypes...), UserPolicy>>
		: public TNativeDelegateValueState<TMulticastDelegate<void(ParamTypes...), UserPolicy>>
	{
		using FSuper = TNativeDelegateValueState<TMulticastDelegate<void(ParamTypes...), UserPolicy>>;

	public:
		using FSuper::FSuper;
		using FSuper::IsBound;
		using FSuper::IsCurrent;
#if WITH_DEV_AUTOMATION_TESTS
		using FSuper::SetCapturedEpochForTest;
#endif

		template<typename CallableType>
		FDelegateHandle AddLambda(CallableType&& Callable)
		{
			if (!IsCurrent())
			{
				return FDelegateHandle();
			}
			this->bHasCppLambda = true;
			return this->GetStorage().AddLambda(Forward<CallableType>(Callable));
		}

		template<typename CallableType>
		FNativeDelegateHandle AddOwnedLambda(UObject* Object, CallableType&& Callable)
		{
			if (!IsCurrent()) return {};
			return this->TrackHandle(this->GetStorage().AddLambda(Forward<CallableType>(Callable)),
				Object, GetNativeDelegateCaptureGeneration());
		}

		FNativeDelegateHandle AddUFunction(UObject* Object, FName Function)
		{
			static_assert((std::is_same_v<ParamTypes, int32> && ...), "Native UFunction adapter requires a verified signature");
			if (!IsCurrent() || !ValidateNativeDelegateFunction(Object, Function, sizeof...(ParamTypes), false)) return {};
			return this->TrackHandle(this->GetStorage().AddUFunction(Object, Function), Object);
		}

		void Remove(const FNativeDelegateHandle& Handle)
		{
			FDelegateHandle Native;
			if (this->ResolveHandle(Handle, Native)) this->GetStorage().Remove(Native);
		}

		bool TryBroadcast(ParamTypes... Params) const
		{
			if (!IsCurrent())
			{
				this->ReportStale("Native delegate invocation rejected a stale or off-thread value");
				return false;
			}
			if (!IsBound())
			{
				this->ReportInactiveBindings();
				return false;
			}
			this->GetStorage().Broadcast(Forward<ParamTypes>(Params)...);
			return true;
		}

		void Broadcast(ParamTypes... Params) const
		{
			if (!IsInGameThread())
			{
				auto Snapshot = this->Storage;
				const uint64 Epoch = this->CapturedEpoch;
				AsyncTask(ENamedThreads::GameThread, [Snapshot = MoveTemp(Snapshot), Arguments = std::make_tuple(Params...), Epoch]() mutable
				{
					if (GetRuntimeEpoch() == Epoch)
						std::apply([&](auto&&... Values) { Snapshot.Broadcast(Values...); }, Arguments);
				});
				return;
			}
			if (!IsCurrent())
			{
				this->ReportStale("Foundation native multicast Broadcast rejected a stale or off-thread value");
				return;
			}
			this->GetStorage().Broadcast(Forward<ParamTypes>(Params)...);
		}

		void Clear()
		{
			if (IsInGameThread())
			{
				this->GetStorage().Clear();
				this->ScriptHandles.Reset();
				this->bHasCppLambda = false;
			}
		}
	};

	DECLARE_DELEGATE(FNativeVoidDelegateStorage);
	DECLARE_DELEGATE_OneParam(FNativeVoidIntDelegateStorage, int32);
	DECLARE_DELEGATE_RetVal_OneParam(int32, FNativeIntIntDelegateStorage, int32);
	DECLARE_MULTICAST_DELEGATE(FNativeVoidMulticastDelegateStorage);
	DECLARE_MULTICAST_DELEGATE_OneParam(FNativeVoidIntMulticastDelegateStorage, int32);

	using FNativeVoidDelegateValue = TNativeSingleDelegateValue<FNativeVoidDelegateStorage>;
	using FNativeVoidIntDelegateValue = TNativeSingleDelegateValue<FNativeVoidIntDelegateStorage>;
	using FNativeIntIntDelegateValue = TNativeSingleDelegateValue<FNativeIntIntDelegateStorage>;
	using FNativeVoidMulticastDelegateValue = TNativeMulticastDelegateValue<FNativeVoidMulticastDelegateStorage>;
	using FNativeVoidIntMulticastDelegateValue = TNativeMulticastDelegateValue<FNativeVoidIntMulticastDelegateStorage>;

	static_assert(std::is_copy_constructible_v<FNativeVoidDelegateValue>);
	static_assert(std::is_copy_constructible_v<FNativeIntIntDelegateValue>);
	static_assert(std::is_copy_assignable_v<FNativeVoidDelegateValue>);
	static_assert(std::is_copy_assignable_v<FNativeIntIntDelegateValue>);
	static_assert(std::is_same_v<decltype(std::declval<const FNativeVoidDelegateValue&>().Execute()), void>);
	static_assert(std::is_same_v<decltype(std::declval<const FNativeIntIntDelegateValue&>().Execute(0)), int32>);
}
