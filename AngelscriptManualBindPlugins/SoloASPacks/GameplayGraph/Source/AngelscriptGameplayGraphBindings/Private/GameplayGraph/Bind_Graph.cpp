// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Migrated from BindUnrealToAngelscript: Binds/GameplayGraph/Bind_Graph.cpp

#include "AngelGraph.h"
#include "Runtime/Launch/Resources/Version.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "AngelscriptManager.h"

#include "Shared/ManualBindHelpers.h"


/// Handle
#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind Force_FGraphUniqueIndex((int32)FAngelscriptBinds::EOrder::Early - 1, [] { FGraphUniqueIndex::StaticStruct()->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT("")); });
#endif
#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind Force_FGraphHandle((int32)FAngelscriptBinds::EOrder::Early - 1, [] { FGraphHandle::StaticStruct()->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT("")); });
#endif
#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind Force_FGraphVertexHandle((int32)FAngelscriptBinds::EOrder::Early - 1, [] { FGraphVertexHandle::StaticStruct()->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT("")); });
#endif
#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind Force_FGraphIslandHandle((int32)FAngelscriptBinds::EOrder::Early - 1, [] { FGraphIslandHandle::StaticStruct()->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT("")); });
#endif

/// UGraph
#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind Force_UGraph((int32)FAngelscriptBinds::EOrder::Early - 1, [] { UGraph::StaticClass()->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT("")); });
#endif

#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind Force_FGraphProperties((int32)FAngelscriptBinds::EOrder::Early - 1, [] { FGraphProperties::StaticStruct()->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT("")); });
#endif

struct FAngelscriptType_FEdgeSpecifier: TManualCppType_WithoutConstruct_WithoutCopy<FEdgeSpecifier>
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override
	{
		return TEXT("FEdgeSpecifier");
	}
	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		OutCppForm.CppType = GetAngelscriptTypeName(Usage); return true;
	}

	bool CanCopy(const FAngelscriptTypeUsage& Usage) const override { return true; }
	bool NeedCopy(const FAngelscriptTypeUsage& Usage) const override { return true; }
	void CopyValue(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override
	{
		*(FEdgeSpecifier*)DestinationPtr = *(FEdgeSpecifier*)SourcePtr;
	}

	bool CanConstruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	bool NeedConstruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	void ConstructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override
	{
		new(DestinationPtr) FEdgeSpecifier(FGraphVertexHandle::Invalid, FGraphVertexHandle::Invalid);
	}
};
AS_FORCE_LINK const FAngelscriptBinds::FBind Declare_FEdgeSpecifier((int32)FAngelscriptBinds::EOrder::Early + 1, [] { FBindFlags Flags; Flags.bPOD = false; auto Binds = FAngelscriptBinds::ValueClass<FEdgeSpecifier>("FEdgeSpecifier", Flags); FAngelscriptType::Register(Binds, new FAngelscriptType_FEdgeSpecifier()); });

using FOnGraphVertexCreatedReal = FOnGraphVertexCreated;
MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FOnGraphVertexCreatedReal, "C++ native multicast delegate")
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FOnGraphVertexCreatedReal_Late((int32)FAngelscriptBinds::EOrder::Late + 10000, [] {
 auto Bind = FAngelscriptBinds::ExistingClass("FOnGraphVertexCreatedReal");
 Bind.Constructor("void f()", [](FOnGraphVertexCreatedReal* Address) { new(Address) FOnGraphVertexCreatedReal(); });
 SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(Bind, "FOnGraphVertexCreatedReal");
 Bind.Method("void Broadcast(const FGraphVertexHandle& A0) const", METHOD_NOJIT(FOnGraphVertexCreatedReal, Broadcast));
 Bind.Method("FOnGraphVertexCreatedReal& opAssign(const FOnGraphVertexCreatedReal& Other)", [](FOnGraphVertexCreatedReal* Address, const FOnGraphVertexCreatedReal& Other) -> FOnGraphVertexCreatedReal* { *Address = Other; return Address; });
 SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(Bind, "FOnGraphVertexCreatedReal");
 Bind.Method("FDelegateHandle AddUFunction(UObject Object, const FName& Function)", [](FOnGraphVertexCreatedReal& Self, UObject* Object, const FName& Function) { return Self.AddUFunction(Object, Function); });
 Bind.Method("void Clear()", [](FOnGraphVertexCreatedReal& Self) { Self.Clear(); });
 Bind.Method("void RemoveAll(const UObject Object) const", [](FOnGraphVertexCreatedReal& Self, const UObject* Object) { Self.RemoveAll(Object); });
 Bind.Method("void Remove(const FDelegateHandle& Handle) const", [](FOnGraphVertexCreatedReal& Self, const FDelegateHandle& Handle) { Self.Remove(Handle); });
 Bind.Method("bool IsBound() const", [](const FOnGraphVertexCreatedReal& Self) { return Self.IsBound(); });
 Bind.Method("bool IsBoundToObject(const UObject Object) const", [](const FOnGraphVertexCreatedReal& Self, const UObject* Object) { return Self.IsBoundToObject(Object); });
});

using FOnGraphIslandCreatedReal = FOnGraphIslandCreated;
MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FOnGraphIslandCreatedReal, "C++ native multicast delegate")
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FOnGraphIslandCreatedReal_Late((int32)FAngelscriptBinds::EOrder::Late + 10000, [] {
 auto Bind = FAngelscriptBinds::ExistingClass("FOnGraphIslandCreatedReal");
 Bind.Constructor("void f()", [](FOnGraphIslandCreatedReal* Address) { new(Address) FOnGraphIslandCreatedReal(); });
 SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(Bind, "FOnGraphIslandCreatedReal");
 Bind.Method("void Broadcast(const FGraphIslandHandle& A0) const", METHOD_NOJIT(FOnGraphIslandCreatedReal, Broadcast));
 Bind.Method("FOnGraphIslandCreatedReal& opAssign(const FOnGraphIslandCreatedReal& Other)", [](FOnGraphIslandCreatedReal* Address, const FOnGraphIslandCreatedReal& Other) -> FOnGraphIslandCreatedReal* { *Address = Other; return Address; });
 SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(Bind, "FOnGraphIslandCreatedReal");
 Bind.Method("FDelegateHandle AddUFunction(UObject Object, const FName& Function)", [](FOnGraphIslandCreatedReal& Self, UObject* Object, const FName& Function) { return Self.AddUFunction(Object, Function); });
 Bind.Method("void Clear()", [](FOnGraphIslandCreatedReal& Self) { Self.Clear(); });
 Bind.Method("void RemoveAll(const UObject Object) const", [](FOnGraphIslandCreatedReal& Self, const UObject* Object) { Self.RemoveAll(Object); });
 Bind.Method("void Remove(const FDelegateHandle& Handle) const", [](FOnGraphIslandCreatedReal& Self, const FDelegateHandle& Handle) { Self.Remove(Handle); });
 Bind.Method("bool IsBound() const", [](const FOnGraphIslandCreatedReal& Self) { return Self.IsBound(); });
 Bind.Method("bool IsBoundToObject(const UObject Object) const", [](const FOnGraphIslandCreatedReal& Self, const UObject* Object) { return Self.IsBoundToObject(Object); });
});

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 does not expose edge delegates [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
using FOnGraphEdgeCreatedReal = FOnGraphEdgeCreated;
MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FOnGraphEdgeCreatedReal, "C++ native multicast delegate")
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FOnGraphEdgeCreatedReal_Late((int32)FAngelscriptBinds::EOrder::Late + 10000, [] {
 auto Bind = FAngelscriptBinds::ExistingClass("FOnGraphEdgeCreatedReal");
 Bind.Constructor("void f()", [](FOnGraphEdgeCreatedReal* Address) { new(Address) FOnGraphEdgeCreatedReal(); });
 SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(Bind, "FOnGraphEdgeCreatedReal");
 Bind.Method("void Broadcast(const FEdgeSpecifier& A0) const", METHOD_NOJIT(FOnGraphEdgeCreatedReal, Broadcast));
 Bind.Method("FOnGraphEdgeCreatedReal& opAssign(const FOnGraphEdgeCreatedReal& Other)", [](FOnGraphEdgeCreatedReal* Address, const FOnGraphEdgeCreatedReal& Other) -> FOnGraphEdgeCreatedReal* { *Address = Other; return Address; });
 SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(Bind, "FOnGraphEdgeCreatedReal");
 Bind.Method("FDelegateHandle AddUFunction(UObject Object, const FName& Function)", [](FOnGraphEdgeCreatedReal& Self, UObject* Object, const FName& Function) { return Self.AddUFunction(Object, Function); });
 Bind.Method("void Clear()", [](FOnGraphEdgeCreatedReal& Self) { Self.Clear(); });
 Bind.Method("void RemoveAll(const UObject Object) const", [](FOnGraphEdgeCreatedReal& Self, const UObject* Object) { Self.RemoveAll(Object); });
 Bind.Method("void Remove(const FDelegateHandle& Handle) const", [](FOnGraphEdgeCreatedReal& Self, const FDelegateHandle& Handle) { Self.Remove(Handle); });
 Bind.Method("bool IsBound() const", [](const FOnGraphEdgeCreatedReal& Self) { return Self.IsBound(); });
 Bind.Method("bool IsBoundToObject(const UObject Object) const", [](const FOnGraphEdgeCreatedReal& Self, const UObject* Object) { return Self.IsBoundToObject(Object); });
});

using FOnGraphEdgeRemovedReal = FOnGraphEdgeRemoved;
MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FOnGraphEdgeRemovedReal, "C++ native multicast delegate")
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FOnGraphEdgeRemovedReal_Late((int32)FAngelscriptBinds::EOrder::Late + 10000, [] {
 auto Bind = FAngelscriptBinds::ExistingClass("FOnGraphEdgeRemovedReal");
 Bind.Constructor("void f()", [](FOnGraphEdgeRemovedReal* Address) { new(Address) FOnGraphEdgeRemovedReal(); });
 SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(Bind, "FOnGraphEdgeRemovedReal");
 Bind.Method("void Broadcast(const FEdgeSpecifier& A0) const", METHOD_NOJIT(FOnGraphEdgeRemovedReal, Broadcast));
 Bind.Method("FOnGraphEdgeRemovedReal& opAssign(const FOnGraphEdgeRemovedReal& Other)", [](FOnGraphEdgeRemovedReal* Address, const FOnGraphEdgeRemovedReal& Other) -> FOnGraphEdgeRemovedReal* { *Address = Other; return Address; });
 SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(Bind, "FOnGraphEdgeRemovedReal");
 Bind.Method("FDelegateHandle AddUFunction(UObject Object, const FName& Function)", [](FOnGraphEdgeRemovedReal& Self, UObject* Object, const FName& Function) { return Self.AddUFunction(Object, Function); });
 Bind.Method("void Clear()", [](FOnGraphEdgeRemovedReal& Self) { Self.Clear(); });
 Bind.Method("void RemoveAll(const UObject Object) const", [](FOnGraphEdgeRemovedReal& Self, const UObject* Object) { Self.RemoveAll(Object); });
 Bind.Method("void Remove(const FDelegateHandle& Handle) const", [](FOnGraphEdgeRemovedReal& Self, const FDelegateHandle& Handle) { Self.Remove(Handle); });
 Bind.Method("bool IsBound() const", [](const FOnGraphEdgeRemovedReal& Self) { return Self.IsBound(); });
 Bind.Method("bool IsBoundToObject(const UObject Object) const", [](const FOnGraphEdgeRemovedReal& Self, const UObject* Object) { return Self.IsBoundToObject(Object); });
});
#endif
// SOLOAS-COMPAT-END


/// Island
#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind Force_UGraphElement((int32)FAngelscriptBinds::EOrder::Early - 1, [] { UGraphElement::StaticClass()->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT("")); });
#endif
#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind Force_UGraphIsland((int32)FAngelscriptBinds::EOrder::Early - 1, [] { UGraphIsland::StaticClass()->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT("")); });
#endif

using FOnGraphIslandConnectedComponentsChangedReal = FOnGraphIslandConnectedComponentsChanged;
MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FOnGraphIslandConnectedComponentsChangedReal, "C++ native multicast delegate")
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FOnGraphIslandConnectedComponentsChangedReal_Late((int32)FAngelscriptBinds::EOrder::Late + 10000, [] {
 auto Bind = FAngelscriptBinds::ExistingClass("FOnGraphIslandConnectedComponentsChangedReal");
 Bind.Constructor("void f()", [](FOnGraphIslandConnectedComponentsChangedReal* Address) { new(Address) FOnGraphIslandConnectedComponentsChangedReal(); });
 SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(Bind, "FOnGraphIslandConnectedComponentsChangedReal");
 Bind.Method("void Broadcast(const FGraphIslandHandle& A0, EGraphIslandConnectivityChange A1) const", METHOD_NOJIT(FOnGraphIslandConnectedComponentsChangedReal, Broadcast));
 Bind.Method("FOnGraphIslandConnectedComponentsChangedReal& opAssign(const FOnGraphIslandConnectedComponentsChangedReal& Other)", [](FOnGraphIslandConnectedComponentsChangedReal* Address, const FOnGraphIslandConnectedComponentsChangedReal& Other) -> FOnGraphIslandConnectedComponentsChangedReal* { *Address = Other; return Address; });
 SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(Bind, "FOnGraphIslandConnectedComponentsChangedReal");
 Bind.Method("FDelegateHandle AddUFunction(UObject Object, const FName& Function)", [](FOnGraphIslandConnectedComponentsChangedReal& Self, UObject* Object, const FName& Function) { return Self.AddUFunction(Object, Function); });
 Bind.Method("void Clear()", [](FOnGraphIslandConnectedComponentsChangedReal& Self) { Self.Clear(); });
 Bind.Method("void RemoveAll(const UObject Object) const", [](FOnGraphIslandConnectedComponentsChangedReal& Self, const UObject* Object) { Self.RemoveAll(Object); });
 Bind.Method("void Remove(const FDelegateHandle& Handle) const", [](FOnGraphIslandConnectedComponentsChangedReal& Self, const FDelegateHandle& Handle) { Self.Remove(Handle); });
 Bind.Method("bool IsBound() const", [](const FOnGraphIslandConnectedComponentsChangedReal& Self) { return Self.IsBound(); });
 Bind.Method("bool IsBoundToObject(const UObject Object) const", [](const FOnGraphIslandConnectedComponentsChangedReal& Self, const UObject* Object) { return Self.IsBoundToObject(Object); });
});

using FOnGraphIslandDestroyedReal = FOnGraphIslandDestroyed;
MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FOnGraphIslandDestroyedReal, "C++ native multicast delegate")
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FOnGraphIslandDestroyedReal_Late((int32)FAngelscriptBinds::EOrder::Late + 10000, [] {
 auto Bind = FAngelscriptBinds::ExistingClass("FOnGraphIslandDestroyedReal");
 Bind.Constructor("void f()", [](FOnGraphIslandDestroyedReal* Address) { new(Address) FOnGraphIslandDestroyedReal(); });
 SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(Bind, "FOnGraphIslandDestroyedReal");
 Bind.Method("void Broadcast(const FGraphIslandHandle& A0) const", METHOD_NOJIT(FOnGraphIslandDestroyedReal, Broadcast));
 Bind.Method("FOnGraphIslandDestroyedReal& opAssign(const FOnGraphIslandDestroyedReal& Other)", [](FOnGraphIslandDestroyedReal* Address, const FOnGraphIslandDestroyedReal& Other) -> FOnGraphIslandDestroyedReal* { *Address = Other; return Address; });
 SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(Bind, "FOnGraphIslandDestroyedReal");
 Bind.Method("FDelegateHandle AddUFunction(UObject Object, const FName& Function)", [](FOnGraphIslandDestroyedReal& Self, UObject* Object, const FName& Function) { return Self.AddUFunction(Object, Function); });
 Bind.Method("void Clear()", [](FOnGraphIslandDestroyedReal& Self) { Self.Clear(); });
 Bind.Method("void RemoveAll(const UObject Object) const", [](FOnGraphIslandDestroyedReal& Self, const UObject* Object) { Self.RemoveAll(Object); });
 Bind.Method("void Remove(const FDelegateHandle& Handle) const", [](FOnGraphIslandDestroyedReal& Self, const FDelegateHandle& Handle) { Self.Remove(Handle); });
 Bind.Method("bool IsBound() const", [](const FOnGraphIslandDestroyedReal& Self) { return Self.IsBound(); });
 Bind.Method("bool IsBoundToObject(const UObject Object) const", [](const FOnGraphIslandDestroyedReal& Self, const UObject* Object) { return Self.IsBoundToObject(Object); });
});

using FOnGraphIslandVertexAddedReal = FOnGraphIslandVertexAdded;
MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FOnGraphIslandVertexAddedReal, "C++ native multicast delegate")
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FOnGraphIslandVertexAddedReal_Late((int32)FAngelscriptBinds::EOrder::Late + 10000, [] {
 auto Bind = FAngelscriptBinds::ExistingClass("FOnGraphIslandVertexAddedReal");
 Bind.Constructor("void f()", [](FOnGraphIslandVertexAddedReal* Address) { new(Address) FOnGraphIslandVertexAddedReal(); });
 SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(Bind, "FOnGraphIslandVertexAddedReal");
 Bind.Method("void Broadcast(const FGraphIslandHandle& A0, const FGraphVertexHandle& A1) const", METHOD_NOJIT(FOnGraphIslandVertexAddedReal, Broadcast));
 Bind.Method("FOnGraphIslandVertexAddedReal& opAssign(const FOnGraphIslandVertexAddedReal& Other)", [](FOnGraphIslandVertexAddedReal* Address, const FOnGraphIslandVertexAddedReal& Other) -> FOnGraphIslandVertexAddedReal* { *Address = Other; return Address; });
 SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(Bind, "FOnGraphIslandVertexAddedReal");
 Bind.Method("FDelegateHandle AddUFunction(UObject Object, const FName& Function)", [](FOnGraphIslandVertexAddedReal& Self, UObject* Object, const FName& Function) { return Self.AddUFunction(Object, Function); });
 Bind.Method("void Clear()", [](FOnGraphIslandVertexAddedReal& Self) { Self.Clear(); });
 Bind.Method("void RemoveAll(const UObject Object) const", [](FOnGraphIslandVertexAddedReal& Self, const UObject* Object) { Self.RemoveAll(Object); });
 Bind.Method("void Remove(const FDelegateHandle& Handle) const", [](FOnGraphIslandVertexAddedReal& Self, const FDelegateHandle& Handle) { Self.Remove(Handle); });
 Bind.Method("bool IsBound() const", [](const FOnGraphIslandVertexAddedReal& Self) { return Self.IsBound(); });
 Bind.Method("bool IsBoundToObject(const UObject Object) const", [](const FOnGraphIslandVertexAddedReal& Self, const UObject* Object) { return Self.IsBoundToObject(Object); });
});

using FOnGraphIslandVertexRemovedReal = FOnGraphIslandVertexRemoved;
MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FOnGraphIslandVertexRemovedReal, "C++ native multicast delegate")
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FOnGraphIslandVertexRemovedReal_Late((int32)FAngelscriptBinds::EOrder::Late + 10000, [] {
 auto Bind = FAngelscriptBinds::ExistingClass("FOnGraphIslandVertexRemovedReal");
 Bind.Constructor("void f()", [](FOnGraphIslandVertexRemovedReal* Address) { new(Address) FOnGraphIslandVertexRemovedReal(); });
 SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(Bind, "FOnGraphIslandVertexRemovedReal");
 Bind.Method("void Broadcast(const FGraphIslandHandle& A0, const FGraphVertexHandle& A1) const", METHOD_NOJIT(FOnGraphIslandVertexRemovedReal, Broadcast));
 Bind.Method("FOnGraphIslandVertexRemovedReal& opAssign(const FOnGraphIslandVertexRemovedReal& Other)", [](FOnGraphIslandVertexRemovedReal* Address, const FOnGraphIslandVertexRemovedReal& Other) -> FOnGraphIslandVertexRemovedReal* { *Address = Other; return Address; });
 SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(Bind, "FOnGraphIslandVertexRemovedReal");
 Bind.Method("FDelegateHandle AddUFunction(UObject Object, const FName& Function)", [](FOnGraphIslandVertexRemovedReal& Self, UObject* Object, const FName& Function) { return Self.AddUFunction(Object, Function); });
 Bind.Method("void Clear()", [](FOnGraphIslandVertexRemovedReal& Self) { Self.Clear(); });
 Bind.Method("void RemoveAll(const UObject Object) const", [](FOnGraphIslandVertexRemovedReal& Self, const UObject* Object) { Self.RemoveAll(Object); });
 Bind.Method("void Remove(const FDelegateHandle& Handle) const", [](FOnGraphIslandVertexRemovedReal& Self, const FDelegateHandle& Handle) { Self.Remove(Handle); });
 Bind.Method("bool IsBound() const", [](const FOnGraphIslandVertexRemovedReal& Self) { return Self.IsBound(); });
 Bind.Method("bool IsBoundToObject(const UObject Object) const", [](const FOnGraphIslandVertexRemovedReal& Self, const UObject* Object) { return Self.IsBoundToObject(Object); });
});


/// Vertex
#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind Force_UGraphVertex((int32)FAngelscriptBinds::EOrder::Early - 1, [] { UGraphVertex::StaticClass()->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT("")); });
#endif

using FOnGraphVertexRemovedReal = FOnGraphVertexRemoved;
MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FOnGraphVertexRemovedReal, "C++ native multicast delegate")
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FOnGraphVertexRemovedReal_Late((int32)FAngelscriptBinds::EOrder::Late + 10000, [] {
 auto Bind = FAngelscriptBinds::ExistingClass("FOnGraphVertexRemovedReal");
 Bind.Constructor("void f()", [](FOnGraphVertexRemovedReal* Address) { new(Address) FOnGraphVertexRemovedReal(); });
 SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(Bind, "FOnGraphVertexRemovedReal");
 Bind.Method("void Broadcast(const FGraphVertexHandle& A0) const", METHOD_NOJIT(FOnGraphVertexRemovedReal, Broadcast));
 Bind.Method("FOnGraphVertexRemovedReal& opAssign(const FOnGraphVertexRemovedReal& Other)", [](FOnGraphVertexRemovedReal* Address, const FOnGraphVertexRemovedReal& Other) -> FOnGraphVertexRemovedReal* { *Address = Other; return Address; });
 SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(Bind, "FOnGraphVertexRemovedReal");
 Bind.Method("FDelegateHandle AddUFunction(UObject Object, const FName& Function)", [](FOnGraphVertexRemovedReal& Self, UObject* Object, const FName& Function) { return Self.AddUFunction(Object, Function); });
 Bind.Method("void Clear()", [](FOnGraphVertexRemovedReal& Self) { Self.Clear(); });
 Bind.Method("void RemoveAll(const UObject Object) const", [](FOnGraphVertexRemovedReal& Self, const UObject* Object) { Self.RemoveAll(Object); });
 Bind.Method("void Remove(const FDelegateHandle& Handle) const", [](FOnGraphVertexRemovedReal& Self, const FDelegateHandle& Handle) { Self.Remove(Handle); });
 Bind.Method("bool IsBound() const", [](const FOnGraphVertexRemovedReal& Self) { return Self.IsBound(); });
 Bind.Method("bool IsBoundToObject(const UObject Object) const", [](const FOnGraphVertexRemovedReal& Self, const UObject* Object) { return Self.IsBoundToObject(Object); });
});

using FOnGraphVertexParentIslandSetReal = FOnGraphVertexParentIslandSet;
MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FOnGraphVertexParentIslandSetReal, "C++ native multicast delegate")
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FOnGraphVertexParentIslandSetReal_Late((int32)FAngelscriptBinds::EOrder::Late + 10000, [] {
 auto Bind = FAngelscriptBinds::ExistingClass("FOnGraphVertexParentIslandSetReal");
 Bind.Constructor("void f()", [](FOnGraphVertexParentIslandSetReal* Address) { new(Address) FOnGraphVertexParentIslandSetReal(); });
 SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(Bind, "FOnGraphVertexParentIslandSetReal");
 Bind.Method("void Broadcast(const FGraphVertexHandle& A0, const FGraphIslandHandle& A1) const", METHOD_NOJIT(FOnGraphVertexParentIslandSetReal, Broadcast));
 Bind.Method("FOnGraphVertexParentIslandSetReal& opAssign(const FOnGraphVertexParentIslandSetReal& Other)", [](FOnGraphVertexParentIslandSetReal* Address, const FOnGraphVertexParentIslandSetReal& Other) -> FOnGraphVertexParentIslandSetReal* { *Address = Other; return Address; });
 SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(Bind, "FOnGraphVertexParentIslandSetReal");
 Bind.Method("FDelegateHandle AddUFunction(UObject Object, const FName& Function)", [](FOnGraphVertexParentIslandSetReal& Self, UObject* Object, const FName& Function) { return Self.AddUFunction(Object, Function); });
 Bind.Method("void Clear()", [](FOnGraphVertexParentIslandSetReal& Self) { Self.Clear(); });
 Bind.Method("void RemoveAll(const UObject Object) const", [](FOnGraphVertexParentIslandSetReal& Self, const UObject* Object) { Self.RemoveAll(Object); });
 Bind.Method("void Remove(const FDelegateHandle& Handle) const", [](FOnGraphVertexParentIslandSetReal& Self, const FDelegateHandle& Handle) { Self.Remove(Handle); });
 Bind.Method("bool IsBound() const", [](const FOnGraphVertexParentIslandSetReal& Self) { return Self.IsBound(); });
 Bind.Method("bool IsBoundToObject(const UObject Object) const", [](const FOnGraphVertexParentIslandSetReal& Self, const UObject* Object) { return Self.IsBoundToObject(Object); });
});


AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGraphUniqueIndex(FAngelscriptBinds::EOrder::Late, []
{
	FAngelscriptBinds::FNamespace ns("FGraphUniqueIndex");

	FAngelscriptBinds::BindGlobalFunction("FGraphUniqueIndex CreateUniqueIndex(bool InIsTemp = false)", &FGraphUniqueIndex::CreateUniqueIndex);
	SCRIPT_BIND_DOCUMENTATION("");

	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGraphUniqueIndex");

	ThisBind.Constructor("void f(bool InIsTemp = false)" , [](FGraphUniqueIndex* Address, bool InIsTemp)
	{
		new(Address) FGraphUniqueIndex(InIsTemp);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true); 
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FGraphUniqueIndex");

	ThisBind.Constructor("void f(FGuid InUniqueIndex, bool InIsTemp = false)" , [](FGraphUniqueIndex* Address, FGuid InUniqueIndex, bool InIsTemp)
	{
		new(Address) FGraphUniqueIndex(InUniqueIndex, InIsTemp);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true); 
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FGraphUniqueIndex");
	
	ThisBind.Method("bool IsValid() const", METHOD_TRIVIAL(FGraphUniqueIndex, IsValid));
	
	ThisBind.Method("bool IsTemporary() const", METHOD_TRIVIAL(FGraphUniqueIndex, IsTemporary));
	ThisBind.Method("void SetTemporary(bool InTemp)", METHODPR_TRIVIAL(void, FGraphUniqueIndex, SetTemporary, (bool InTemp)));

	ThisBind.Method("FGraphUniqueIndex NextUniqueIndex() const", METHOD_TRIVIAL(FGraphUniqueIndex, NextUniqueIndex));

	ThisBind.Method("bool OpEqual(const FGraphUniqueIndex& Other) const", METHODPR_TRIVIAL(bool, FGraphUniqueIndex, operator==, (const FGraphUniqueIndex& Other) const));
	ThisBind.Method("bool OpNotEqual(const FGraphUniqueIndex& Other) const", METHODPR_TRIVIAL(bool, FGraphUniqueIndex, operator!=, (const FGraphUniqueIndex& Other) const));
	ThisBind.Method("int opCmp(const FGraphUniqueIndex& Other) const", [](const FGraphUniqueIndex& ThisStruct, const FGraphUniqueIndex& Other)
	{
		if ( ThisStruct < Other) return -1;
		else if ( ThisStruct == Other) return 0;
		else return 1;
	});

	ThisBind.Method("FString ToString() const", METHOD_TRIVIAL(FGraphUniqueIndex, ToString));
});

template <typename T>
void Bind_FGraphHandle_Common(FAngelscriptBinds& ThisBind)
{
	ThisBind.Method("bool IsValid() const", METHOD_TRIVIAL(T, IsValid));
	
	ThisBind.Method("bool IsComplete() const", METHOD_TRIVIAL(T, IsComplete));
	SCRIPT_BIND_DOCUMENTATION("IsValid() && HasElement()")
	
	ThisBind.Method("bool HasElement() const", METHOD_TRIVIAL(T, HasElement));
	if constexpr (std::is_same_v<T, FGraphVertexHandle>)
	{
		SCRIPT_BIND_DOCUMENTATION("Graph->GetVertices().Contains(*this)");
	}
	else if constexpr (std::is_same_v<T, FGraphIslandHandle>)
	{
		SCRIPT_BIND_DOCUMENTATION("Graph->GetIslands().Contains(*this)");
	}
	
	ThisBind.Method("FGraphUniqueIndex GetUniqueIndex() const", METHOD_TRIVIAL(T, GetUniqueIndex));
	ThisBind.Method("UGraph GetGraph() const", METHOD_TRIVIAL(T, GetGraph));

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 compares handles through the base type [test: Editor build]
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 5
	ThisBind.Method("bool OpEqual(const FGraphHandle& Other) const", [](const T& ThisStruct, const FGraphHandle& Other) { return ThisStruct == Other; });
	ThisBind.Method("bool OpNotEqual(const FGraphHandle& Other) const", [](const T& ThisStruct, const FGraphHandle& Other) { return ThisStruct != Other; });
#else
	ThisBind.Method("bool OpEqual(const FGraphHandle& Other) const", [](const T& Self, const T& Other) { return Self == Other; });
	ThisBind.Method("bool OpNotEqual(const FGraphHandle& Other) const", [](const T& Self, const T& Other) { return Self != Other; });
#endif
// SOLOAS-COMPAT-END
	ThisBind.Method("int opCmp(const FGraphHandle& Other) const", [](const T& ThisStruct, const T& Other)
	{
		if ( ThisStruct < Other) return -1;
		else if ( ThisStruct == Other) return 0;
		else return 1;
	});
}

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGraphHandle(FAngelscriptBinds::EOrder::Late, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGraphHandle");

	ThisBind.Constructor("void f(const FGraphUniqueIndex& InUniqueIndex, UGraph InGraph)" , [](FGraphHandle* Address, const FGraphUniqueIndex& InUniqueIndex, UGraph* InGraph)
	{
		new(Address) FGraphHandle(InUniqueIndex, InGraph);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true); 
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FGraphHandle");
	
	Bind_FGraphHandle_Common<FGraphHandle>(ThisBind);
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGraphVertexHandle(FAngelscriptBinds::EOrder::Late, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGraphVertexHandle");

	ThisBind.Constructor("void f(const FGraphUniqueIndex& InUniqueIndex, UGraph InGraph)" , [](FGraphVertexHandle* Address, const FGraphUniqueIndex& InUniqueIndex, UGraph* InGraph)
	{
		new(Address) FGraphVertexHandle(InUniqueIndex, InGraph);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true); 
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FGraphVertexHandle");
	
	Bind_FGraphHandle_Common<FGraphVertexHandle>(ThisBind);

	ThisBind.Method("UGraphVertex GetVertex() const", METHOD_TRIVIAL(FGraphVertexHandle, GetVertex));

	ThisBind.Method("FGraphHandle& ToFGraphHandle()", [](FGraphVertexHandle& Address)-> FGraphHandle&
	{
		return Address;
	});
	ThisBind.Method("const FGraphHandle& ToFGraphHandleConst()", [](const FGraphVertexHandle& Address)-> const FGraphHandle&
	{
		return Address;
	});
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGraphIslandHandle(FAngelscriptBinds::EOrder::Late, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGraphIslandHandle");

	ThisBind.Constructor("void f(const FGraphUniqueIndex& InUniqueIndex, UGraph InGraph)" , [](FGraphIslandHandle* Address, const FGraphUniqueIndex& InUniqueIndex, UGraph* InGraph)
	{
		new(Address) FGraphIslandHandle(InUniqueIndex, InGraph);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true); 
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FGraphIslandHandle");
	
	Bind_FGraphHandle_Common<FGraphIslandHandle>(ThisBind);

	ThisBind.Method("UGraphIsland GetIsland() const", METHOD_TRIVIAL(FGraphIslandHandle, GetIsland));

	ThisBind.Method("FGraphHandle& ToFGraphHandle()", [](FGraphIslandHandle& Address)-> FGraphHandle&
	{
		return Address;
	});
	ThisBind.Method("const FGraphHandle& ToFGraphHandleConst()", [](const FGraphIslandHandle& Address)-> const FGraphHandle&
	{
		return Address;
	});
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGraphProperties(static_cast<int32>(FAngelscriptBinds::EOrder::Normal),[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGraphProperties");

	ThisBind.Property("bool bGenerateIslands", &FGraphProperties::bGenerateIslands);

	ThisBind.Method("bool OpEqual(const FGraphProperties& Rhs)", [](const FGraphProperties& Lhs, const FGraphProperties& Rhs)
	{
		return Lhs == Rhs;
	});
	ThisBind.Method("bool OpNotEqual(const FGraphProperties& Rhs)", [](const FGraphProperties& Lhs, const FGraphProperties& Rhs)
	{
		return Lhs != Rhs;
	});
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FEdgeSpecifier(static_cast<int32>(FAngelscriptBinds::EOrder::Normal),[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FEdgeSpecifier");

	ThisBind.Constructor("void f()" , [](FEdgeSpecifier* Address)
	{
		new(Address) FEdgeSpecifier(FGraphVertexHandle::Invalid, FGraphVertexHandle::Invalid);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true); 
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FEdgeSpecifier");

	ThisBind.Constructor("void f(const FGraphVertexHandle& InVertexHandle1, const FGraphVertexHandle& InVertexHandle2)" , [](FEdgeSpecifier* Address, const FGraphVertexHandle& InVertexHandle1, const FGraphVertexHandle& InVertexHandle2)
	{
		new(Address) FEdgeSpecifier(InVertexHandle1, InVertexHandle2);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true); 
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FEdgeSpecifier");

	ThisBind.Constructor("void f(const FEdgeSpecifier& Other)" , [](FEdgeSpecifier* Address, const FEdgeSpecifier& Other)
	{
		new(Address) FEdgeSpecifier(Other.GetVertexHandle1(), Other.GetVertexHandle2());
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true); 
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FEdgeSpecifier");

	ThisBind.Method("FEdgeSpecifier& opAssign(const FEdgeSpecifier& Other)", [](FEdgeSpecifier& ThisStruct, const FEdgeSpecifier& Other)
	{
		ThisStruct = FEdgeSpecifier(Other.GetVertexHandle1(), Other.GetVertexHandle2());
	});

	ThisBind.Method("bool OpEqual(const FEdgeSpecifier& Rhs)", [](const FEdgeSpecifier& Lhs, const FEdgeSpecifier& Rhs)
	{
		return Lhs == Rhs;
	});
	ThisBind.Method("bool OpNotEqual(const FEdgeSpecifier& Rhs)", [](const FEdgeSpecifier& Lhs, const FEdgeSpecifier& Rhs)
	{
		return Lhs != Rhs;
	});

	ThisBind.Method("const FGraphVertexHandle& GetVertexHandle1() const", METHOD_TRIVIAL(FEdgeSpecifier, GetVertexHandle1));
	ThisBind.Method("const FGraphVertexHandle& GetVertexHandle2() const", METHOD_TRIVIAL(FEdgeSpecifier, GetVertexHandle2));
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UGraph(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UGraph");

	ThisBind.Property("FOnGraphVertexCreatedReal OnVertexCreated", &UGraph::OnVertexCreated);
	ThisBind.Property("FOnGraphIslandCreatedReal OnIslandCreated", &UGraph::OnIslandCreated);
// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 does not expose edge delegates [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
	ThisBind.Property("FOnGraphEdgeCreatedReal OnEdgeCreated", &UGraph::OnEdgeCreated);
	ThisBind.Property("FOnGraphEdgeRemovedReal OnEdgeRemoved", &UGraph::OnEdgeRemoved);
#endif
// SOLOAS-COMPAT-END
	
	ThisBind.Method("void Empty()", METHOD_TRIVIAL(UGraph, Empty));

	ThisBind.Method("void InitializeFromProperties(const FGraphProperties& Properties)", METHODPR_TRIVIAL(void, UGraph, InitializeFromProperties, (const FGraphProperties& Properties)));

	ThisBind.Method("FGraphVertexHandle GetCompleteNodeHandle(const FGraphVertexHandle& InHandle) const", METHODPR_TRIVIAL(FGraphVertexHandle, UGraph, GetCompleteNodeHandle, (const FGraphVertexHandle& InHandle) const));
	SCRIPT_BIND_DOCUMENTATION("Given a node handle, find the handle in the current graph with a proper element set.")


	ThisBind.Method("FGraphVertexHandle CreateVertex(FGraphUniqueIndex InUniqueIndex = FGraphUniqueIndex::CreateUniqueIndex(false))", METHODPR_TRIVIAL(FGraphVertexHandle, UGraph, CreateVertex, (FGraphUniqueIndex InUniqueIndex)));
	SCRIPT_BIND_DOCUMENTATION("Create a node with the specified subclass, adds it to the graph, and returns a handle to it.")

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 has no graph handle change API [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
	ThisBind.Method("void ChangeVertexHandle(const FGraphVertexHandle& OldVertexHandle, const FGraphVertexHandle& NewVertexHandle)", METHODPR_TRIVIAL(void, UGraph, ChangeVertexHandle, (const FGraphVertexHandle& OldVertexHandle, const FGraphVertexHandle& NewVertexHandle)));
	SCRIPT_BIND_DOCUMENTATION("Changes a node handle, updating all the references. The vertex must exist.")
#endif
// SOLOAS-COMPAT-END

	ThisBind.Method("void CreateBulkEdges(TArray<FEdgeSpecifier> NodesToConnect)", [](UGraph* Obj, TArray<FEdgeSpecifier> NodesToConnect) -> void
	{
		return Obj->CreateBulkEdges(MoveTemp(NodesToConnect));
	});
	SCRIPT_BIND_DOCUMENTATION("Creates edges in bulk. This is more efficient than calling CreateEdge multiple times since we will only try to assign a node to an island once.\n"
		"copy \"NodesToConnect\" Array here, so original Array can be still useful.")

	ThisBind.Method("void RemoveVertex(const FGraphVertexHandle& NodeHandle)", METHODPR_TRIVIAL(void, UGraph, RemoveVertex, (const FGraphVertexHandle& NodeHandle)));
	SCRIPT_BIND_DOCUMENTATION("Removes a node from the graph along with any edges that contain it.")

	ThisBind.Method("void RemoveBulkVertices(const TArray<FGraphVertexHandle>& InHandles)", METHODPR_TRIVIAL(void, UGraph, RemoveBulkVertices, (const TArray<FGraphVertexHandle>& InHandles)));
	SCRIPT_BIND_DOCUMENTATION("")

// SOLOAS-COMPAT-BEGIN(<5.6) Older engines do not expose graph edge removal [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 6)
	ThisBind.Method("void RemoveEdge(const FGraphVertexHandle& VertexHandleA, const FGraphVertexHandle& VertexHandleB)", METHODPR_TRIVIAL(void, UGraph, RemoveEdge, (const FGraphVertexHandle& VertexHandleA, const FGraphVertexHandle& VertexHandleB)));
	SCRIPT_BIND_DOCUMENTATION("Removes an edge between two nodes")
#endif
// SOLOAS-COMPAT-END

	ThisBind.Method("void FinalizeVertex(const FGraphVertexHandle& InHandle)", METHODPR_TRIVIAL(void, UGraph, FinalizeVertex,(const FGraphVertexHandle& InHandle)));
	SCRIPT_BIND_DOCUMENTATION("This should be called immediately after a node and any relevant edges have been added to the graph.")

	ThisBind.Method("void RemoveIsland(const FGraphIslandHandle& IslandHandle)", METHODPR_TRIVIAL(void, UGraph, RemoveIsland, (const FGraphIslandHandle& IslandHandle)));
	SCRIPT_BIND_DOCUMENTATION("Remove an island from the graph.")

	ThisBind.Method("void RefreshIslandConnectivity(const FGraphIslandHandle& IslandHandle)", METHODPR_TRIVIAL(void, UGraph, RefreshIslandConnectivity, (const FGraphIslandHandle& IslandHandle)));
	SCRIPT_BIND_DOCUMENTATION("Refresh the connectivity of the given island (re-check to see whether it should be split).")

	ThisBind.Method("int32 NumVertices() const", METHODPR_TRIVIAL(int32, UGraph, NumVertices, () const));
	SCRIPT_BIND_DOCUMENTATION("")

	ThisBind.Method("int32 NumIslands() const", METHODPR_TRIVIAL(int32, UGraph, NumIslands, () const));
	SCRIPT_BIND_DOCUMENTATION("")

	ThisBind.Method("const TMap<FGraphVertexHandle, TObjectPtr<UGraphVertex>>& GetVertices() const", [](const UGraph* Obj) -> const TMap<FGraphVertexHandle, TObjectPtr<UGraphVertex>>&
	{
		return Obj->GetVertices();
	});
	SCRIPT_BIND_DOCUMENTATION("")

	ThisBind.Method("const TMap<FGraphIslandHandle, TObjectPtr<UGraphIsland>>& GetIslands() const",[](const UGraph* Obj) -> const TMap<FGraphIslandHandle, TObjectPtr<UGraphIsland>>&
	{
		return Obj->GetIslands();
	});
	SCRIPT_BIND_DOCUMENTATION("")

	ThisBind.Method("const FGraphProperties& GetProperties() const", METHODPR_TRIVIAL(const FGraphProperties&, UGraph, GetProperties, () const));
	SCRIPT_BIND_DOCUMENTATION("")

	ThisBind.Method("UGraphVertex GetSafeVertexFromHandle(const FGraphVertexHandle& Handle) const", METHODPR_TRIVIAL(UGraphVertex*, UGraph, GetSafeVertexFromHandle, (const FGraphVertexHandle& Handle) const));
	SCRIPT_BIND_DOCUMENTATION("")

	ThisBind.Method("UGraphIsland GetSafeIslandFromHandle(const FGraphIslandHandle& Handle) const", METHODPR_TRIVIAL(UGraphIsland*, UGraph, GetSafeIslandFromHandle, (const FGraphIslandHandle& Handle) const));
	SCRIPT_BIND_DOCUMENTATION("")
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UGraphElement(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UGraphElement");
	
	ThisBind.Method("EGraphElementType GetElementType() const", METHOD_TRIVIAL(UGraphElement, GetElementType));
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UGraphVertex(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UGraphVertex");

	ThisBind.Property("FOnGraphVertexRemovedReal OnVertexRemoved", &UGraphVertex::OnVertexRemoved);
	ThisBind.Property("FOnGraphVertexParentIslandSetReal OnParentIslandSet", &UGraphVertex::OnParentIslandSet);
	
	ThisBind.Method("FGraphVertexHandle Handle() const", METHOD_TRIVIAL(UGraphVertex, Handle));

	ThisBind.Method("bool HasEdgeTo(const FGraphVertexHandle& Other) const", METHODPR_TRIVIAL(bool, UGraphVertex, HasEdgeTo, (const FGraphVertexHandle& Other) const));

	ThisBind.Method("int32 NumEdges() const", METHOD_TRIVIAL(UGraphVertex, NumEdges));

	ThisBind.Method("const FGraphIslandHandle& GetParentIsland() const", METHOD_TRIVIAL(UGraphVertex, GetParentIsland));

	ThisBind.Method("const TSet<FGraphVertexHandle>& GetEdges() const", METHOD_TRIVIAL(UGraphVertex, GetEdges));

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 has no edge handle change API [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
	ThisBind.Method("void ChangeEdgeVertexHandle(const FGraphVertexHandle& OldVertexHandle, const FGraphVertexHandle& NewVertexHandle)", METHODPR_TRIVIAL(void, UGraphVertex, ChangeEdgeVertexHandle, (const FGraphVertexHandle& OldVertexHandle, const FGraphVertexHandle& NewVertexHandle)));
	SCRIPT_BIND_DOCUMENTATION("Changes an edge vertex handle. The vertex must exist.")
#endif
// SOLOAS-COMPAT-END
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UGraphIsland(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UGraphIsland");

	ThisBind.Property("FOnGraphIslandVertexAddedReal OnVertexAdded", &UGraphIsland::OnVertexAdded);
	ThisBind.Property("FOnGraphIslandVertexRemovedReal OnVertexRemoved", &UGraphIsland::OnVertexRemoved);
	ThisBind.Property("FOnGraphIslandDestroyedReal OnDestroyed", &UGraphIsland::OnDestroyed);
	ThisBind.Property("FOnGraphIslandConnectedComponentsChangedReal OnConnectivityChanged", &UGraphIsland::OnConnectivityChanged);
	
	ThisBind.Method("FGraphIslandHandle Handle() const", METHOD_TRIVIAL(UGraphIsland, Handle));

	ThisBind.Method("bool IsEmpty() const", METHOD_TRIVIAL(UGraphIsland, IsEmpty));

	ThisBind.Method("const TSet<FGraphVertexHandle>& GetVertices() const", METHOD_TRIVIAL(UGraphIsland, GetVertices));

	ThisBind.Method("int32 Num() const", METHOD_TRIVIAL(UGraphIsland, Num));

	ThisBind.Method("bool IsOperationAllowed(EGraphIslandOperations Op) const", METHODPR_TRIVIAL(bool, UGraphIsland, IsOperationAllowed, (EGraphIslandOperations Op) const));
	ThisBind.Method("void SetOperationAllowed(EGraphIslandOperations Op, bool bAllowed)", METHODPR_TRIVIAL(void, UGraphIsland, SetOperationAllowed, (EGraphIslandOperations Op, bool bAllowed)));

	ThisBind.Method("void AddVertex(const FGraphVertexHandle& Node)", METHODPR_TRIVIAL(void, UGraphIsland, AddVertex,(const FGraphVertexHandle& Node)));
	ThisBind.Method("void RemoveVertex(const FGraphVertexHandle& Node)", METHODPR_TRIVIAL(void, UGraphIsland, RemoveVertex, (const FGraphVertexHandle& Node)));

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 has no island handle change API [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
	ThisBind.Method("void ChangeVertexHandle(const FGraphVertexHandle& OldVertexHandle, const FGraphVertexHandle& NewVertexHandle)", METHODPR_TRIVIAL(void, UGraphIsland, ChangeVertexHandle, (const FGraphVertexHandle& OldVertexHandle, const FGraphVertexHandle& NewVertexHandle)));
	SCRIPT_BIND_DOCUMENTATION("Changes a node handle. The vertex must exist. ")
#endif
// SOLOAS-COMPAT-END
});
