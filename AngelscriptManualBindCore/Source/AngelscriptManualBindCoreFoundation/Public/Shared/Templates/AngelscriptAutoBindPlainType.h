// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

#include <type_traits>
#include <new>

namespace AngelscriptAutoBind::Foundation
{
	/** Value-only lifecycle facts used by later Foundation specializations. */
	struct FPlainTypeLifecyclePolicy
	{
		bool bDefaultConstructible = false;
		bool bCopyConstructible = false;
		bool bDestructible = false;
		bool bNoDefault = false;
		bool bNoCopy = false;
		int32 Size = 0;
		int32 Alignment = 0;
	};

	template<typename T>
	struct TPlainTypeLifecycle
	{
		static constexpr bool bDefaultConstructible = std::is_default_constructible_v<T>;
		static constexpr bool bCopyConstructible = std::is_copy_constructible_v<T>;
		static constexpr bool bDestructible = std::is_destructible_v<T>;
		static constexpr bool bNoDefault = !bDefaultConstructible;
		static constexpr bool bNoCopy = !bCopyConstructible;
		static constexpr int32 Size = static_cast<int32>(sizeof(T));
		static constexpr int32 Alignment = static_cast<int32>(alignof(T));

		static constexpr FPlainTypeLifecyclePolicy GetPolicy()
		{
			return {bDefaultConstructible, bCopyConstructible, bDestructible, bNoDefault, bNoCopy, Size, Alignment};
		}

		static bool Construct(void* Address)
		{
			if constexpr (bDefaultConstructible)
			{
				if (Address == nullptr || reinterpret_cast<UPTRINT>(Address) % alignof(T) != 0)
				{
					return false;
				}
				new (Address) T();
				return true;
			}
			else
			{
				return false;
			}
		}
		static bool CopyConstruct(void* Address, const void* Source)
		{
			if constexpr (bCopyConstructible)
			{
				if (Address == nullptr || Source == nullptr
					|| reinterpret_cast<UPTRINT>(Address) % alignof(T) != 0
					|| reinterpret_cast<UPTRINT>(Source) % alignof(T) != 0)
				{
					return false;
				}
				new (Address) T(*static_cast<const T*>(Source));
				return true;
			}
			else
			{
				return false;
			}
		}
		static bool Destruct(void* Address)
		{
			if constexpr (bDestructible)
			{
				if (Address == nullptr || reinterpret_cast<UPTRINT>(Address) % alignof(T) != 0)
				{
					return false;
				}
				static_cast<T*>(Address)->~T();
				return true;
			}
			else
			{
				return false;
			}
		}
	};

	template<>
	struct TPlainTypeLifecycle<void>
	{
		static constexpr bool bDefaultConstructible = false;
		static constexpr bool bCopyConstructible = false;
		static constexpr bool bDestructible = false;
		static constexpr bool bNoDefault = true;
		static constexpr bool bNoCopy = true;
		static constexpr int32 Size = 0;
		static constexpr int32 Alignment = 0;
		static constexpr FPlainTypeLifecyclePolicy GetPolicy()
		{
			return {false, false, false, true, true, 0, 0};
		}
		static bool Construct(void*) { return false; }
		static bool CopyConstruct(void*, const void*) { return false; }
		static bool Destruct(void*) { return false; }
	};

	template<typename T>
	inline constexpr FPlainTypeLifecyclePolicy PlainTypeLifecyclePolicy = TPlainTypeLifecycle<T>::GetPolicy();

	template<typename T>
	struct TFoundationTypeDeclaration
	{
		static const TCHAR* Get() { return nullptr; }
	};
}

/** Declares a stable, compile-time-owned script spelling without registering it. */
#define DECLARE_AUTOBIND_TYPE_DECLARATION(CppType, ScriptName) \
	static_assert(!std::is_same_v<std::remove_cv_t<CppType>, float> \
		&& !std::is_same_v<std::remove_cv_t<CppType>, double>, \
		"float and double declarations must use the runtime resolver"); \
	template<> struct AngelscriptAutoBind::Foundation::TFoundationTypeDeclaration<CppType> \
	{ static const TCHAR* Get() { return TEXT(ScriptName); } };
