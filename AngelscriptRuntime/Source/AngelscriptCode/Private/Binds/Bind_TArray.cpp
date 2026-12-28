#include "AngelscriptBinds/Bind_TArray.h"
                                                                                                 
#include "Compat/SoloASRuntimeCompat.h"
                                                                                               
                                                                                                                   
#include "ClassGenerator/AngelscriptPropertyInitialization.h"
                                                                                                                 

#include "AngelscriptBinds.h"
                                                                                                             
#include "SoloASEngineCompat.h"
                                                                                                           
                                                                                       
// SOLOAS-COMPAT-BEGIN(<5.7) UE 5.6 has FORCEINLINE but no inline-hint spelling [test: ASRegression]
#if SOLOAS_UE_BEFORE(5, 7)
#define UE_FORCEINLINE_HINT FORCEINLINE
#endif
// SOLOAS-COMPAT-END
                                                                                     
#include "AngelscriptDocs.h"
#include "AngelscriptManager.h"

#include "ClassGenerator/ASClass.h"

#include "Containers/ScriptArray.h"
#include "Templates/Greater.h"
#include "UObject/UnrealType.h"
#include "UObject/GarbageCollectionSchema.h"

#include "StartAngelscriptHeaders.h"
#include "as_context.h"
#include "as_scriptengine.h"
#include "as_scriptfunction.h"
#include "EndAngelscriptHeaders.h"

#include "AngelscriptBinds/Bind_TArray_Functions.h"

#if AS_ITERATOR_DEBUGGING
thread_local static TArray<void*, TInlineAllocator<16>> GArraysBeingIterated;

static bool CheckArrayIteratorDebug(FScriptArray& Array)
{
	if (GArraysBeingIterated.Contains(&Array))
	{
		FAngelscriptManager::Throw("TArray is being modified during for loop iteration");
		return false;
	}

	return true;
}
#endif

#if AS_REFERENCE_DEBUGGING
static void InvalidateReferencesToArray(FScriptArray& Array, FArrayOperations* Ops)
{
	asCContext* Context = (asCContext*)asGetActiveContext();
	if (Context != nullptr)
	{
		Context->InvalidateReferencesToMemoryBlock(Array.GetData(), Array.GetAllocatedSize(Ops->NumBytesPerElement));
	}
}
#endif

FString FAngelscriptArrayType::GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const 
{
	return TEXT("TArray");
}

bool FAngelscriptArrayType::CanQueryPropertyType() const { return false; }

bool FAngelscriptArrayType::HasReferences(const FAngelscriptTypeUsage& Usage) const 
{
	return Usage.SubTypes.Num() == 1 && Usage.SubTypes[0].HasReferences();
}

void FAngelscriptArrayType::EmitReferenceInfo(const FAngelscriptTypeUsage& Usage, FGCReferenceParams& Params) const 
{
	check(HasReferences(Usage));

	int32 ElementSize = Usage.SubTypes[0].Type->GetValueSize(Usage.SubTypes[0]);
	UE::GC::FSchemaBuilder InnerSchema(ElementSize);

	if (Usage.SubTypes[0].Type->IsObjectPointer())
	{
		Params.Schema->Add(UE::GC::DeclareMember(Params.Names.Top(), Params.AtOffset, UE::GC::EMemberType::ReferenceArray, InnerSchema.Build()));
	}
	else
	{
		FGCReferenceParams InnerParams = Params;
		InnerParams.Schema = &InnerSchema;
		InnerParams.AtOffset = 0;
		Usage.SubTypes[0].EmitReferenceInfo(InnerParams);

		Params.Schema->Add(UE::GC::DeclareMember(Params.Names.Top(), Params.AtOffset, UE::GC::EMemberType::StructArray, InnerSchema.Build()));
	}
}

bool FAngelscriptArrayType::CanCreateProperty(const FAngelscriptTypeUsage& Usage) const 
{
	if (Usage.SubTypes.Num() != 1)
		return false;
	return Usage.SubTypes[0].CanCreateProperty();
}

FProperty* FAngelscriptArrayType::CreateProperty(const FAngelscriptTypeUsage& Usage, const FPropertyParams& Params) const 
{
                                                                                                                        
#if 0
                                                                                                                      
                                                                                                             
	auto* ArrayProp = new FArrayProperty(Params.Outer, Params.PropertyName, RF_Public);
                                                                                                           
                                                                                                                 
#endif
	auto* ArrayProp = CastFieldChecked<FArrayProperty>(
		CreateAngelscriptProperty(FArrayProperty::StaticClass(), Params.Outer, Params.PropertyName));
                                                                                                               

	FPropertyParams InnerParams = Params;
	InnerParams.Outer = ArrayProp;
	InnerParams.PropertyName = *(Params.PropertyName.ToString() + TEXT("_Inner"));
	ArrayProp->Inner = Usage.SubTypes[0].CreateProperty(InnerParams);

	return ArrayProp;
}

bool FAngelscriptArrayType::MatchesProperty(const FAngelscriptTypeUsage& Usage, const FProperty* Property, EPropertyMatchType MatchType) const
{
	if (Usage.SubTypes.Num() != 1)
		return false;

	const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property);
	if (ArrayProp == nullptr)
		return false;

	return Usage.SubTypes[0].MatchesProperty(ArrayProp->Inner, FAngelscriptType::EPropertyMatchType::InContainer);
}

bool FAngelscriptArrayType::CanCopy(const FAngelscriptTypeUsage& Usage) const 
{
	return Usage.SubTypes.Num() == 1 && Usage.SubTypes[0].CanCopy()
		&& Usage.SubTypes[0].CanConstruct() && Usage.SubTypes[0].CanDestruct();
}
bool FAngelscriptArrayType::NeedCopy(const FAngelscriptTypeUsage& Usage) const  { return true; }
void FAngelscriptArrayType::CopyValue(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const 
{
	const FAngelscriptTypeUsage& SubType = Usage.SubTypes[0];
	FScriptArray& SourceArray = *(FScriptArray*)SourcePtr;
	FScriptArray& DestinationArray = *(FScriptArray*)DestinationPtr;
	int32 ElementSize = Usage.SubTypes[0].GetValueSize();
	int32 ElementAlignment = Usage.SubTypes[0].GetValueAlignment();

	int32 SourceNum = SourceArray.Num();
	int32 DestNum = DestinationArray.Num();

	if (!SubType.NeedCopy())
	{
		// Totally POD-typed, so just do a direct copy instead of shenanigans
		if (SourceNum > DestNum)
			DestinationArray.Add(SourceNum - DestNum, ElementSize, ElementAlignment);
		else if(DestNum > SourceNum)
			DestinationArray.Remove(SourceNum, DestNum - SourceNum, ElementSize, ElementAlignment);
		FMemory::Memcpy(DestinationArray.GetData(), SourceArray.GetData(), SourceNum * ElementSize);
		return;
	}

	if (SourceNum > DestNum)
	{
		DestinationArray.Add(SourceNum - DestNum, ElementSize, ElementAlignment);

		if (SubType.NeedConstruct())
		{
			for (int32 i = DestNum; i < SourceNum; ++i)
				SubType.ConstructValue((void*)((SIZE_T)DestinationArray.GetData() + (i * ElementSize)));
		}
	}
	else if (DestNum > SourceNum)
	{
		if (SubType.NeedDestruct())
		{
			for (int32 i = SourceNum; i < DestNum; ++i)
				SubType.DestructValue((void*)((SIZE_T)DestinationArray.GetData() + (i * ElementSize)));
		}

		DestinationArray.Remove(SourceNum, DestNum - SourceNum, ElementSize, ElementAlignment);
	}

	for (int32 i = 0; i < SourceNum; ++i)
	{
		SubType.CopyValue(
			(void*)((SIZE_T)SourceArray.GetData() + (i * ElementSize)),
			(void*)((SIZE_T)DestinationArray.GetData() + (i * ElementSize)));
	}
}

bool FAngelscriptArrayType::CanConstruct(const FAngelscriptTypeUsage& Usage) const 
{
	return Usage.SubTypes.Num() == 1;
}
bool FAngelscriptArrayType::NeedConstruct(const FAngelscriptTypeUsage& Usage) const  { return true; }
void FAngelscriptArrayType::ConstructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const 
{
	new(DestinationPtr) FScriptArray();
}

bool FAngelscriptArrayType::CanDestruct(const FAngelscriptTypeUsage& Usage) const 
{
	return Usage.SubTypes.Num() == 1 && Usage.SubTypes[0].CanDestruct();
}
bool FAngelscriptArrayType::NeedDestruct(const FAngelscriptTypeUsage& Usage) const  { return true; }
void FAngelscriptArrayType::DestructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const 
{
	const FAngelscriptTypeUsage& SubType = Usage.SubTypes[0];
	FScriptArray& Array = *(FScriptArray*)DestinationPtr;

	int32 ElementSize = SubType.GetValueSize();
	int32 SourceNum = Array.Num();

	if (SubType.NeedDestruct())
	{
		for (int32 i = 0; i < SourceNum; ++i)
			SubType.DestructValue((void*)((SIZE_T)Array.GetData() + (i * ElementSize)));
	}


	Array.~FScriptArray();
}

int32 FAngelscriptArrayType::GetValueSize(const FAngelscriptTypeUsage& Usage) const 
{
	return sizeof(FScriptArray);
}

int32 FAngelscriptArrayType::GetValueAlignment(const FAngelscriptTypeUsage& Usage) const
{
	return alignof(FScriptArray);
}

bool FAngelscriptArrayType::CanBeArgument(const FAngelscriptTypeUsage& Usage) const  { return true; }
void FAngelscriptArrayType::SetArgument(const FAngelscriptTypeUsage& Usage, int32 ArgumentIndex, class asIScriptContext* Context, struct FFrame& Stack, const FArgData& Data) const 
{
	FScriptArray* Arg = (FScriptArray*)Data.StackPtr;
	new(Arg) FScriptArray();

	if (Usage.bIsReference)
	{
		FScriptArray& Ref = Stack.StepCompiledInRef<FArrayProperty,FScriptArray>(Arg);
		Context->SetArgAddress(ArgumentIndex, &Ref);
	}
	else
	{
		Stack.StepCompiledIn<FArrayProperty>(Arg);
		Context->SetArgObject(ArgumentIndex, Arg);
	}
}

bool FAngelscriptArrayType::CanBeReturned(const FAngelscriptTypeUsage& Usage) const 
{
	return true;
}

void FAngelscriptArrayType::GetReturnValue(const FAngelscriptTypeUsage& Usage, class asIScriptContext* Context, void* Destination) const 
{
	if (Usage.bIsReference)
	{
		*(void**)Destination = Context->GetReturnAddress();
	}
	else
	{
		void* ReturnedObject = Context->GetReturnObject();
		if (ReturnedObject == nullptr)
			return;
		CopyValue(Usage, ReturnedObject, Destination);
	}
}

bool FAngelscriptArrayType::CanCompare(const FAngelscriptTypeUsage& Usage) const 
{
	return Usage.SubTypes.Num() == 1 && Usage.SubTypes[0].CanCompare();
}

bool FAngelscriptArrayType::IsValueEqual(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const 
{
	const FAngelscriptTypeUsage& SubType = Usage.SubTypes[0];
	FScriptArray& SourceArray = *(FScriptArray*)SourcePtr;
	FScriptArray& DestArray = *(FScriptArray*)DestinationPtr;

	check(SubType.CanCompare());

	int32 ElementSize = SubType.GetValueSize();
	int32 SourceNum = SourceArray.Num();
	int32 DestNum = DestArray.Num();

	if (SourceNum != DestNum)
		return false;

	for (int32 i = 0; i < SourceNum; ++i)
	{
		void* SourceValue = (void*)((SIZE_T)SourceArray.GetData() + (i * ElementSize));
		void* DestValue = (void*)((SIZE_T)DestArray.GetData() + (i * ElementSize));

		if (!SubType.IsValueEqual(SourceValue, DestValue))
			return false;
	}

	return true;
}

bool FAngelscriptArrayType::CanCompareForHotReload(const FAngelscriptTypeUsage& Usage) const 
{
	return Usage.SubTypes.Num() == 1 && Usage.SubTypes[0].CanCompareForHotReload();
}

bool FAngelscriptArrayType::IsValueEqualForHotReload(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const 
{
	const FAngelscriptTypeUsage& SubType = Usage.SubTypes[0];
	FScriptArray& SourceArray = *(FScriptArray*)SourcePtr;
	FScriptArray& DestArray = *(FScriptArray*)DestinationPtr;

	check(SubType.CanCompareForHotReload());

	int32 ElementSize = SubType.GetValueSize();
	int32 SourceNum = SourceArray.Num();
	int32 DestNum = DestArray.Num();

	if (SourceNum != DestNum)
		return false;

	for (int32 i = 0; i < SourceNum; ++i)
	{
		void* SourceValue = (void*)((SIZE_T)SourceArray.GetData() + (i * ElementSize));
		void* DestValue = (void*)((SIZE_T)DestArray.GetData() + (i * ElementSize));

		if (!SubType.IsValueEqualForHotReload(SourceValue, DestValue))
			return false;
	}

	return true;
}

bool FAngelscriptArrayType::GetDebuggerValue(const FAngelscriptTypeUsage& Usage, void* Address, struct FDebuggerValue& Value) const
{
	if (Usage.SubTypes.Num() != 1)
		return false;

	const FAngelscriptTypeUsage& SubType = Usage.SubTypes[0];
	FScriptArray& Array = Usage.ResolvePrimitive<FScriptArray>(Address);

	Value.Usage = Usage;
	Value.Address = Address;
	Value.bHasMembers = true;
	Value.Type = Usage.GetAngelscriptDeclaration();

	int32 Num = Array.Num();
	if (Num == 0)
	{
		Value.Value = TEXT("Empty");
	}
	else
	{
		Value.Value = FString::Printf(TEXT("Num = %d"), Num);
	}

	return true;
}

bool FAngelscriptArrayType::GetDebuggerScope(const FAngelscriptTypeUsage& Usage, void* Address, struct FDebuggerScope& Scope) const
{
	if (Usage.SubTypes.Num() != 1)
		return false;

	const FAngelscriptTypeUsage& SubType = Usage.SubTypes[0];
	FScriptArray& Array = Usage.ResolvePrimitive<FScriptArray>(Address);

	int32 Num = Array.Num();
	int32 ElementSize = SubType.GetValueSize();

	for (int32 i = 0; i < Num; ++i)
	{
		void* ElemPtr = (void*)((SIZE_T)Array.GetData() + (i * ElementSize));

		FDebuggerValue ElemValue;
		if (SubType.GetDebuggerValue(ElemPtr, ElemValue))
		{
			ElemValue.Name = FString::Printf(TEXT("[%d]"), i);
			Scope.Values.Add(MoveTemp(ElemValue));
		}
	}

	{
		FDebuggerValue NumValue;
		NumValue.Name = TEXT("Num");
		NumValue.Type = TEXT("int");
		NumValue.Value = LexToString(Array.Num());
                                                                                                                      
#if 0
                                                                                                                    
		NumValue.SetAddressToMonitor(&Array.ArrayNum, sizeof(int32));
                                                                                                               
#endif
		NumValue.SetAddressToMonitor(&Array, sizeof(FScriptArray));
                                                                                                             
		Scope.Values.Add(MoveTemp(NumValue));
	}

	return true;
}

bool FAngelscriptArrayType::GetDebuggerMember(const FAngelscriptTypeUsage& Usage, void* Address, const FString& Member, struct FDebuggerValue& Value) const
{
	if (Usage.SubTypes.Num() != 1)
		return false;

	const FAngelscriptTypeUsage& SubType = Usage.SubTypes[0];
	FScriptArray& Array = Usage.ResolvePrimitive<FScriptArray>(Address);

	if (Member.StartsWith(TEXT("[")) && Member.EndsWith(TEXT("]")))
	{
		FString Number = Member.Mid(1, Member.Len() - 2);
		if (!Number.IsNumeric())
			return false;

		int32 Index = -1;
		LexFromString(Index, *Number);

		if (!Array.IsValidIndex(Index))
			return false;

		int32 ElementSize = SubType.GetValueSize();
		void* ElemPtr = (void*)((SIZE_T)Array.GetData() + (Index * ElementSize));

		if (SubType.GetDebuggerValue(ElemPtr, Value))
		{
			Value.Name = FString::Printf(TEXT("[%d]"), Index);
			return true;
		}

		return false;
	}
	else if (Member == TEXT("Num"))
	{
		Value.Name = TEXT("Num");
		Value.Type = TEXT("int");
		Value.Value = LexToString(Array.Num());
		return true;
	}

	return true;
}

bool FAngelscriptArrayType::GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const
{
	if (Usage.SubTypes.Num() != 1)
		return false;

	FCppForm CppInner;
	if (Usage.SubTypes[0].GetCppForm(CppInner))
	{
		if (CppInner.CppType.Len() != 0 && !CppInner.bDisallowNativeNest)
		{
			OutCppForm.CppType = FString::Printf(TEXT("TArray<%s>"), *CppInner.CppType);
			OutCppForm.CppHeader = CppInner.CppHeader;
		}

		if (CppInner.CppGenericType.Len() != 0)
		{
			OutCppForm.CppGenericType = FString::Printf(TEXT("TArray<%s>"), *CppInner.CppGenericType);
		}
	}

	OutCppForm.TemplateObjectForm = TEXT("FScriptArray");
	return true;
}

FScriptArray& FArrayOperations::OpAssign(FScriptArray& DestinationArray, asCObjectType* Meta, FScriptArray& SourceArray)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(DestinationArray))
		return DestinationArray;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(DestinationArray, Ops);
#endif

	int32 ElementSize = Ops->NumBytesPerElement;
	int32 ElementAlignment = Ops->Alignment;
	int32 SourceNum = SourceArray.Num();
	int32 DestNum = DestinationArray.Num();
	if (!Ops->bNeedCopy)
	{
		// Totally POD-typed, so just do a direct copy instead of shenanigans
		if (SourceNum > DestNum)
			DestinationArray.Add(SourceNum - DestNum, ElementSize, ElementAlignment);
		else if(DestNum > SourceNum)
			DestinationArray.Remove(SourceNum, DestNum - SourceNum, ElementSize, ElementAlignment);
		FMemory::Memcpy(DestinationArray.GetData(), SourceArray.GetData(), SourceNum * ElementSize);
		return DestinationArray;
	}

	if (SourceNum > DestNum)
	{
		DestinationArray.Add(SourceNum - DestNum, ElementSize, ElementAlignment);

		if (Ops->bNeedConstruct)
		{
			for (int32 i = DestNum; i < SourceNum; ++i)
				Ops->Type.ConstructValue((void*)((SIZE_T)DestinationArray.GetData() + (i * ElementSize)));
		}
	}
	else if (DestNum > SourceNum)
	{
		if (Ops->bNeedDestruct)
		{
			for (int32 i = SourceNum; i < DestNum; ++i)
				Ops->Type.DestructValue((void*)((SIZE_T)DestinationArray.GetData() + (i * ElementSize)));
		}

		DestinationArray.Remove(SourceNum, DestNum - SourceNum, ElementSize, ElementAlignment);
	}

	for (int32 i = 0; i < SourceNum; ++i)
	{
		Ops->Type.CopyValue(
			(void*)((SIZE_T)SourceArray.GetData() + (i * ElementSize)),
			(void*)((SIZE_T)DestinationArray.GetData() + (i * ElementSize)));
	}

	return DestinationArray;
}

#if AS_REFERENCE_DEBUGGING || AS_ITERATOR_DEBUGGING
void FArrayOperations::Destruct(FScriptArray& Arr, asCObjectType* Meta)
{
	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (Ops->bNeedDestruct)
	{
		for (int32 i = 0, Num = Arr.Num(); i < Num; ++i)
			Ops->Type.DestructValue(Ops->Get(Arr, i));
	}

	Arr.~FScriptArray();
}
#endif

bool FArrayOperations::OpEquals(FScriptArray& ArrayA, asCObjectType* Meta, FScriptArray& ArrayB)
{
	auto* Ops = GetArrayOperations(Meta);
	if (!Ops->bCanCompare)
	{
		FAngelscriptManager::Throw("Cannot compare element type for equality.");
		return false;
	}

	if (ArrayA.Num() != ArrayB.Num())
		return false;

	for (int32 i = 0, Count = ArrayA.Num(); i < Count; ++i)
	{
		if (!Ops->Type.IsValueEqual(Ops->Get(ArrayA, i), Ops->Get(ArrayB, i)))
			return false;
	}

	return true;
}

void FArrayOperations::Add(FScriptArray& Arr, asCObjectType* Meta, void* Value)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

#if DO_CHECK
	CheckAddress(Arr, Meta, Value);
#endif
	int32 AddIndex = Arr.Add(1, Ops->NumBytesPerElement, Ops->Alignment);
	void* DestinationAddr = Ops->Get(Arr, AddIndex);

	if (Ops->bNeedCopy)
	{
		if (Ops->bNeedConstruct)
			Ops->Type.ConstructValue(DestinationAddr);
		Ops->Type.CopyValue(Value, DestinationAddr);
	}
	else
	{
		FMemory::Memcpy(DestinationAddr, Value, Ops->NumBytesPerElement);
	}
}

void FArrayOperations::Append(FScriptArray& DestinationArray, asCObjectType* Meta, FScriptArray& SourceArray)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(DestinationArray))
		return;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(DestinationArray, Ops);
#endif

	int32 ElementSize = Ops->NumBytesPerElement;
	int32 SourceNum = SourceArray.Num();
	int32 DestNum = DestinationArray.Num();

	DestinationArray.Add(SourceNum, ElementSize, Ops->Alignment);

	if (!Ops->bNeedCopy)
	{
		// Totally POD-typed, so just do a direct copy instead of shenanigans
		FMemory::Memcpy(Ops->Get(DestinationArray, DestNum), SourceArray.GetData(), SourceNum * ElementSize);
	}
	else
	{
		for (int32 i = 0; i < SourceNum; ++i)
		{
			if (Ops->bNeedConstruct)
			{
				Ops->Type.ConstructValue(Ops->Get(DestinationArray, DestNum + i));
			}

			Ops->Type.CopyValue(
				Ops->Get(SourceArray, i),
				Ops->Get(DestinationArray, DestNum + i));
		}
	}
}

void FArrayOperations::Shuffle(FScriptArray& Array, asCObjectType* Meta)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Array))
		return;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Array, Ops);
#endif

	int32 ElementSize = Ops->NumBytesPerElement;
	int32 ArrayNum = Array.Num();

	int32 LastIndex = ArrayNum - 1;
	for (int32 i = 0; i <= LastIndex; ++i)
	{
		int32 Index = FMath::RandRange(i, LastIndex);
		if (i != Index)
		{
			FMemory::Memswap(
				Ops->Get(Array, i),
				Ops->Get(Array, Index),
				ElementSize
			);
		}
	}
}

void FArrayOperations::Swap(FScriptArray& Arr, asCObjectType* Meta, int32 FirstIndexToSwap, int32 SecondIndexToSwap)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (!Arr.IsValidIndex(FirstIndexToSwap) || !Arr.IsValidIndex(SecondIndexToSwap))
	{
		FAngelscriptManager::Throw("Array index out of bounds.");
		return;
	}

	Arr.SwapMemory(FirstIndexToSwap, SecondIndexToSwap, Ops->NumBytesPerElement);
}

void FArrayOperations::MoveAssignFrom(FScriptArray& Arr, asCObjectType* Meta, FScriptArray& OtherArray)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
	if (!CheckArrayIteratorDebug(OtherArray))
		return;
#endif

	if (&OtherArray == &Arr)
	{
		FAngelscriptManager::Throw("Cannot move assign an array into itself.");
		return;
	}

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
	InvalidateReferencesToArray(OtherArray, Ops);
#endif

	Arr.MoveAssign(OtherArray, Ops->NumBytesPerElement, Ops->Alignment);
}

void FArrayOperations::Insert(FScriptArray& Arr, asCObjectType* Meta, void* Value, int32 Index)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	if (Index > Arr.Num() || Index < 0)
	{
		FAngelscriptManager::Throw("Array index out of bounds. Need to insert between 0 and ArraySize");
		return;
	}

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

#if DO_CHECK
	CheckAddress(Arr, Meta, Value);
#endif
	const int32 ElementSize = Ops->NumBytesPerElement;
	Arr.Insert(Index, 1, ElementSize, Ops->Alignment);

	void* DestinationAddr = Ops->Get(Arr, Index);

	if (Ops->bNeedCopy)
	{
		if (Ops->bNeedConstruct)
			Ops->Type.ConstructValue(DestinationAddr);
		Ops->Type.CopyValue(Value, DestinationAddr);
	}
	else
	{
		FMemory::Memcpy(DestinationAddr, Value, Ops->NumBytesPerElement);	
	}
}

bool FArrayOperations::AddUnique(FScriptArray& Arr, asCObjectType* Meta, void* Value)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return false;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (Ops->bCanCompare)
	{
		for (int32 i = 0, Num = Arr.Num(); i < Num; ++i)
		{
			if (Ops->Type.IsValueEqual(Ops->Get(Arr, i), Value))
				return false;
		}
	}
	else
	{
		FAngelscriptManager::Throw("Cannot AddUnique, array element type cannot be compared for equality");
		return false;
	}

	int32 AddIndex = Arr.Add(1, Ops->NumBytesPerElement, Ops->Alignment);
	void* DestinationAddr = Ops->Get(Arr, AddIndex);

	if (Ops->bNeedCopy)
	{
		if (Ops->bNeedConstruct)
			Ops->Type.ConstructValue(DestinationAddr);
		Ops->Type.CopyValue(Value, DestinationAddr);
	}
	else
	{
		FMemory::Memcpy(DestinationAddr, Value, Ops->NumBytesPerElement);
	}

	return true;
}

void FArrayOperations::Empty(FScriptArray& Arr, asCObjectType* Meta, int32 ReservedSize)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (Ops->bNeedDestruct)
	{
		for (int32 i = 0, Num = Arr.Num(); i < Num; ++i)
			Ops->Type.DestructValue(Ops->Get(Arr, i));
	}
	Arr.Empty(ReservedSize, Ops->NumBytesPerElement, Ops->Alignment);
}

void FArrayOperations::Reset(FScriptArray& Arr, asCObjectType* Meta, int32 ReservedSize)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (Ops->bNeedDestruct)
	{
		for (int32 i = 0, Num = Arr.Num(); i < Num; ++i)
			Ops->Type.DestructValue(Ops->Get(Arr, i));
	}
	Arr.Empty(FMath::Max(Arr.GetSlack() + Arr.Num(), ReservedSize), Ops->NumBytesPerElement, Ops->Alignment);
}

void FArrayOperations::Reserve(FScriptArray& Arr, asCObjectType* Meta, int32 ReservedSize)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	if (Arr.Num() > ReservedSize)
		ReservedSize = Arr.Num();

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

                                                                                                              
#if 0
                                                                                                            
	Arr.ResizeTo(ReservedSize, Ops->NumBytesPerElement, Ops->Alignment);
                                                                                                       
#endif
	const int32 OriginalNum = Arr.Num();
	Arr.SetNumUninitialized(
		ReservedSize, Ops->NumBytesPerElement, Ops->Alignment, EAllowShrinking::No);
	Arr.SetNumUninitialized(
		OriginalNum, Ops->NumBytesPerElement, Ops->Alignment, EAllowShrinking::No);
                                                                                                     
}

void FArrayOperations::SetNum(FScriptArray& Arr, asCObjectType* Meta, int32 NewNum)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	if (NewNum < 0)
	{
		FAngelscriptManager::Throw("Invalid negative Num");
		return;
	}

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	// Destruct values we no longer have
	if (Ops->bNeedDestruct && NewNum < Arr.Num())
	{
		for (int32 i = NewNum, Num = Arr.Num(); i < Num; ++i)
			Ops->Type.DestructValue(Ops->Get(Arr, i));
	}

	int32 PrevNum = Arr.Num();
                                                                                                             
#if 0
                                                                                                           
	Arr.ResizeTo(NewNum, Ops->NumBytesPerElement, Ops->Alignment);
	Arr.ArrayNum = NewNum;
                                                                                                      
#endif
	Arr.SetNumUninitialized(
		NewNum, Ops->NumBytesPerElement, Ops->Alignment, EAllowShrinking::Yes);
                                                                                                    

	// Default construct values we added
	if (NewNum > PrevNum)
	{
		if (Ops->bNeedConstruct)
		{
			for (int32 i = PrevNum; i < NewNum; ++i)
				Ops->Type.ConstructValue(Ops->Get(Arr, i));
		}
		else
		{
			FMemory::Memzero(Ops->Get(Arr, PrevNum), (NewNum - PrevNum) * Ops->NumBytesPerElement);
		}
	}
}

void FArrayOperations::ThrowOutOfBounds()
{
	FAngelscriptManager::Throw("Array index out of bounds.");
}

void FArrayOperations::Copy(FScriptArray& Arr, asCObjectType* Meta, FScriptArray& SourceArray, int32 SourceIndex, int32 Count, int32 TargetIndex)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	if (&SourceArray == &Arr)
	{
		FAngelscriptManager::Throw("Cannot copy an array into itself.");
		return;
	}

	if (Count < 0)
	{
		FAngelscriptManager::Throw("Count should not be negative.");
		return;
	}

                                                                                                                       
#if 0
                                                                                                                     
	if (SourceIndex < 0 || (SourceIndex + Count) > SourceArray.ArrayNum)
                                                                                                                
#endif
	if (SourceIndex < 0 || (SourceIndex + Count) > SourceArray.Num())
                                                                                                              
	{
		FAngelscriptManager::Throw("Source array out of bounds.");
		return;
	}

                                                                                                                       
#if 0
                                                                                                                     
	if (TargetIndex < 0 || (TargetIndex + Count) > Arr.ArrayNum)
                                                                                                                
#endif
	if (TargetIndex < 0 || (TargetIndex + Count) > Arr.Num())
                                                                                                              
	{
		FAngelscriptManager::Throw("Target array out of bounds.");
		return;
	}

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	for (int32 i = 0; i < Count; ++i)
	{
		auto SourceAddr = Ops->Get(SourceArray, i + SourceIndex);
		auto DestinationAddr = Ops->Get(Arr, i + TargetIndex);

		if (Ops->bNeedCopy)
			Ops->Type.CopyValue(SourceAddr, DestinationAddr);
		else
			FMemory::Memcpy(DestinationAddr, SourceAddr, Ops->NumBytesPerElement);
	}
}

void FArrayOperations::SetNumZeroed(FScriptArray& Arr, asCObjectType* Meta, int32 NewNum)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	if (NewNum < 0)
	{
		FAngelscriptManager::Throw("Invalid negative Num");
		return;
	}

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (Ops->bNeedCopy)
	{
		FAngelscriptManager::Throw("SetNumZeroed can only be used on primitive or POD types");
		return;
	}

	int32 PrevNum = Arr.Num();
                                                                                                                   
#if 0
                                                                                                                 
	Arr.ResizeTo(NewNum, Ops->NumBytesPerElement, Ops->Alignment);
	Arr.ArrayNum = NewNum;
                                                                                                            
#endif
	Arr.SetNumUninitialized(
		NewNum, Ops->NumBytesPerElement, Ops->Alignment, EAllowShrinking::Yes);
                                                                                                          

	if(NewNum > PrevNum)
		FMemory::Memzero(Ops->Get(Arr, PrevNum), (NewNum - PrevNum) * Ops->NumBytesPerElement);
}

int32 FArrayOperations::RemoveSingle(FScriptArray& Arr, asCObjectType* Meta, void* Value)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return 0;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (!Ops->bCanCompare)
	{
		FAngelscriptManager::Throw("Cannot RemoveSingle, array element type cannot be compared for equality");
		return 0;
	}

	for (int32 i = 0, Num = Arr.Num(); i < Num; ++i)
	{
		if (Ops->Type.IsValueEqual(Ops->Get(Arr, i), Value))
		{
			Ops->Type.DestructValue(Ops->Get(Arr, i));
			Arr.Remove(i, 1, Ops->NumBytesPerElement, Ops->Alignment);
			return 1;
		}
	}
	return 0;
}

int32 FArrayOperations::Remove(FScriptArray& Arr, asCObjectType* Meta, void* Value)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return 0;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (!Ops->bCanCompare)
	{
		FAngelscriptManager::Throw("Cannot Remove, array element type cannot be compared for equality");
		return 0;
	}

#if DO_CHECK
	CheckAddress(Arr, Meta, Value);
#endif
	int NumRemoved = 0;
	for (int32 i = Arr.Num() - 1; i >= 0; --i)
	{
		if (Ops->Type.IsValueEqual(Ops->Get(Arr, i), Value))
		{
			Ops->Type.DestructValue(Ops->Get(Arr, i));
			Arr.Remove(i, 1, Ops->NumBytesPerElement, Ops->Alignment);
			NumRemoved++;
		}
	}
	return NumRemoved;
}

int32 FArrayOperations::RemoveSingleSwap(FScriptArray& Arr, asCObjectType* Meta, void* Value, bool bAllowShrinking)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return 0;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (!Ops->bCanCompare)
	{
		FAngelscriptManager::Throw("Cannot RemoveSingleSwap, array element type cannot be compared for equality");
		return 0;
	}

	for (int32 i = 0, Num = Arr.Num(); i < Num; ++i)
	{
		if (Ops->Type.IsValueEqual(Ops->Get(Arr, i), Value))
		{
			Ops->Type.DestructValue(Ops->Get(Arr, i));

			int32 SwapWith = Arr.Num() - 1;
			if (SwapWith != i)
				FMemory::Memcpy(Ops->Get(Arr, i), Ops->Get(Arr, SwapWith), Ops->NumBytesPerElement);
			Arr.Remove(SwapWith, 1, Ops->NumBytesPerElement, Ops->Alignment, bAllowShrinking ? EAllowShrinking::Yes : EAllowShrinking::No);
			return 1;
		}
	}
	return 0;
}

int32 FArrayOperations::RemoveSwap(FScriptArray& Arr, asCObjectType* Meta, void* Value, bool bAllowShrinking)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return 0;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (!Ops->bCanCompare)
	{
		FAngelscriptManager::Throw("Cannot RemoveSwap, array element type cannot be compared for equality");
		return 0;
	}

#if DO_CHECK
	CheckAddress(Arr, Meta, Value);
#endif
	int32 NumRemoved = 0;
	for (int32 i = 0, Num = Arr.Num(); i < Num; ++i)
	{
		if (Ops->Type.IsValueEqual(Ops->Get(Arr, i), Value))
		{
			Ops->Type.DestructValue(Ops->Get(Arr, i));

			int32 SwapWith = Arr.Num() - 1;
			if (SwapWith != i)
				FMemory::Memcpy(Ops->Get(Arr, i), Ops->Get(Arr, SwapWith), Ops->NumBytesPerElement);
			Arr.Remove(SwapWith, 1, Ops->NumBytesPerElement, Ops->Alignment, bAllowShrinking ? EAllowShrinking::Yes : EAllowShrinking::No);

			Num--;
			i--;
			NumRemoved++;
		}
	}
	return NumRemoved;
}

void FArrayOperations::RemoveAt(FScriptArray& Arr, asCObjectType* Meta, int32 Index)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (!Arr.IsValidIndex(Index))
	{
		FAngelscriptManager::Throw("Array index out of bounds.");
		return;
	}

	if (Ops->bNeedDestruct)
	{
		Ops->Type.DestructValue(Ops->Get(Arr, Index));
	}

	Arr.Remove(Index, 1, Ops->NumBytesPerElement, Ops->Alignment);
}

void FArrayOperations::RemoveAtSwap(FScriptArray& Arr, asCObjectType* Meta, int32 Index, bool bAllowShrinking)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	if (!Arr.IsValidIndex(Index))
	{
		FAngelscriptManager::Throw("Array index out of bounds.");
		return;
	}

	if (Ops->bNeedDestruct)
	{
		Ops->Type.DestructValue(Ops->Get(Arr, Index));
	}

	int32 SwapWith = Arr.Num() - 1;
	if (SwapWith != Index)
		FMemory::Memcpy(Ops->Get(Arr, Index), Ops->Get(Arr, SwapWith), Ops->NumBytesPerElement);
	Arr.Remove(SwapWith, 1, Ops->NumBytesPerElement, Ops->Alignment, bAllowShrinking ? EAllowShrinking::Yes : EAllowShrinking::No);
}

struct FScriptArraySortIterator
{
	FScriptArraySortIterator() {}

	FScriptArraySortIterator(FScriptArray& ScriptArray, int StartIndex, int ArrayStride)
		: Container(&ScriptArray)
		, Index(StartIndex)
		, Stride(ArrayStride)
	{
	}

	FScriptArraySortIterator(const FScriptArraySortIterator& Other)
		: Container(Other.Container)
		, Index(Other.Index)
		, Stride(Other.Stride)
	{
	}

	FScriptArraySortIterator& operator++()
	{
		++Index;
		return *this;
	}

	FScriptArraySortIterator operator++(int)
	{
		FScriptArraySortIterator Tmp(*this);
		++Index;
		return Tmp;
	}

	FScriptArraySortIterator& operator--()
	{
		--Index;
		return *this;
	}

	FScriptArraySortIterator operator--(int)
	{
		FScriptArraySortIterator Tmp(*this);
		--Index;
		return Tmp;
	}

	FScriptArraySortIterator operator+(FScriptArraySortIterator& Other) const
	{
		FScriptArraySortIterator Tmp(*this);
		Tmp.Index += Other.Index;
		return Tmp;
	}

	FScriptArraySortIterator operator+(int Count) const
	{
		FScriptArraySortIterator Tmp(*this);
		Tmp.Index += Count;
		return Tmp;
	}

	FScriptArraySortIterator operator-(FScriptArraySortIterator& Other) const
	{
		FScriptArraySortIterator Tmp(*this);
		Tmp.Index -= Other.Index;
		return Tmp;
	}

	FScriptArraySortIterator operator-(int Count) const
	{
		FScriptArraySortIterator Tmp(*this);
		Tmp.Index -= Count;
		return Tmp;
	}

	operator int() const
	{
		return Index;
	}

	UE_FORCEINLINE_HINT FScriptArraySortIterator& operator*()
	{
		return *this;
	}

	UE_FORCEINLINE_HINT FScriptArraySortIterator operator[](int Offset)
	{
		FScriptArraySortIterator Tmp(*this);
		Tmp.Index += Offset;
		return Tmp;
	}

	void* GetElementPtr()
	{
		return (void*)((SIZE_T)Container->GetData() + (Stride * Index));
	}

	UE_FORCEINLINE_HINT explicit operator bool() const
	{
		return Container->IsValidIndex(Index);
	}

	UE_FORCEINLINE_HINT bool operator==(const FScriptArraySortIterator& Rhs) const
	{
		return Index == Rhs.Index;
	}

	FScriptArray* Container;
	int Index;
	int Stride;
};

void Swap(FScriptArraySortIterator A, FScriptArraySortIterator B)
{
	void* Tmp = FMemory_Alloca(A.Stride);
	FMemory::Memcpy(Tmp, A.GetElementPtr(), A.Stride);
	FMemory::Memcpy(A.GetElementPtr(), B.GetElementPtr(), A.Stride);
	FMemory::Memcpy(B.GetElementPtr(), Tmp, A.Stride);
}

void FArrayOperations::Sort(FScriptArray& Arr, asCObjectType* Meta, bool bDescendingOrder)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	// Emit a cycle counter. Dynamic script object sorts are relatively slow so this way
	// it is more visible if a large script array is being sorted.
	QUICK_SCOPE_CYCLE_COUNTER(Angelscript_TArray_Sort);

	auto* Ops = GetArrayOperations(Meta);
	const int32 Size = Ops->NumBytesPerElement;

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	FScriptArraySortIterator Iterator(Arr, 0, Ops->NumBytesPerElement);

	if (Ops->CompareFunction != nullptr)
	{
		FAngelscriptContext Context;

		bool bDerefPointer = Ops->bIsObjectPointer;
		                                                                                            
// SOLOAS-COMPAT-BEGIN(<5.8) UE 5.7 IntroSort accepts pointers only [test: ASRegression]
		SoloASBridge::Compat::IntroSort(
			Iterator,
			Arr.Num(),
			FIdentityFunctor(),
			[&](FScriptArraySortIterator A, FScriptArraySortIterator B) -> bool
			{
				void* AElem = A.GetElementPtr();
				void* BElem = B.GetElementPtr();

				if (bDerefPointer)
				{
					AElem = *(void**)AElem;
					BElem = *(void**)BElem;

					if (AElem == nullptr)
						return !bDescendingOrder;
					else if (BElem == nullptr)
						return bDescendingOrder;
				}

				Context->Prepare(Ops->CompareFunction);
				Context->SetObject(AElem);
				Context->SetArgAddress(0, BElem);
				Context->Execute();

				int Result = (int)Context->GetReturnDWord();
				if (Result <= 0)
					return !bDescendingOrder;
				else
					return bDescendingOrder;
			}
		);
// SOLOAS-COMPAT-END
                                                                                          

		return;
	}

	// If the array is of a primitive type, use native C++ sorts
	asCDataType SubDataType = Meta->templateSubTypes[0];
	if (SubDataType.IsPrimitive())
	{
		if (SubDataType.IsEnumType() || SubDataType.GetTokenType() == ttUInt8)
		{
			check(SubDataType.GetSizeInMemoryBytes() == 1);
			if (bDescendingOrder)
				((TArray<uint8>*)&Arr)->Sort(TGreater<uint8>());
			else
				((TArray<uint8>*)&Arr)->Sort();
			return;
		}
		else if (SubDataType.GetTokenType() == ttFloat32)
		{
			if (bDescendingOrder)
				((TArray<float>*)&Arr)->Sort(TGreater<float>());
			else
				((TArray<float>*)&Arr)->Sort();
			return;
		}
		else if (SubDataType.GetTokenType() == ttFloat64)
		{
			if (bDescendingOrder)
				((TArray<double>*)&Arr)->Sort(TGreater<double>());
			else
				((TArray<double>*)&Arr)->Sort();
			return;
		}
		else if (SubDataType.GetTokenType() == ttInt)
		{
			if (bDescendingOrder)
				((TArray<int32>*)&Arr)->Sort(TGreater<int32>());
			else
				((TArray<int32>*)&Arr)->Sort();
			return;
		}
		else if (SubDataType.GetTokenType() == ttInt64)
		{
			if (bDescendingOrder)
				((TArray<int64>*)&Arr)->Sort(TGreater<int64>());
			else
				((TArray<int64>*)&Arr)->Sort();
			return;
		}
		else if (SubDataType.GetTokenType() == ttUInt)
		{
			if (bDescendingOrder)
				((TArray<uint32>*)&Arr)->Sort(TGreater<uint32>());
			else
				((TArray<uint32>*)&Arr)->Sort();
			return;
		}
		else if (SubDataType.GetTokenType() == ttUInt64)
		{
			if (bDescendingOrder)
				((TArray<uint64>*)&Arr)->Sort(TGreater<uint64>());
			else
				((TArray<uint64>*)&Arr)->Sort();
			return;
		}
		else if (SubDataType.GetTokenType() == ttUInt16)
		{
			if (bDescendingOrder)
				((TArray<uint16>*)&Arr)->Sort(TGreater<uint16>());
			else
				((TArray<uint16>*)&Arr)->Sort();
			return;
		}
		else if (SubDataType.GetTokenType() == ttInt16)
		{
			if (bDescendingOrder)
				((TArray<int16>*)&Arr)->Sort(TGreater<int16>());
			else
				((TArray<int16>*)&Arr)->Sort();
			return;
		}
		else if (SubDataType.GetTokenType() == ttInt8)
		{
			if (bDescendingOrder)
				((TArray<int8>*)&Arr)->Sort(TGreater<int8>());
			else
				((TArray<int8>*)&Arr)->Sort();
			return;
		}
	}
	
	if (!Ops->Type.IsOrdered())
	{
		const FString FunctionDecl = FString::Format(TEXT("int opCmp({0}) const"), { Ops->Type.GetFriendlyTypeName() });
		const FString Error = FString::Format(TEXT("Array element type not sortable. To sort TArray<{0}>, {1} needs to be implemented."), { *Ops->Type.GetFriendlyTypeName(), FunctionDecl });
		FAngelscriptManager::Throw(TCHAR_TO_ANSI(*Error));
		return;
	}

	// Fall back to sorting using FAngelscriptType.CompareOrder()
	                                                                                            
// SOLOAS-COMPAT-BEGIN(<5.8) UE 5.7 IntroSort accepts pointers only [test: ASRegression]
	SoloASBridge::Compat::IntroSort(
		Iterator,
		Arr.Num(),
		FIdentityFunctor(),
		[&](FScriptArraySortIterator A, FScriptArraySortIterator B) -> bool
		{
			void* AElem = A.GetElementPtr();
			void* BElem = B.GetElementPtr();

			int Result = Ops->Type.CompareOrder(AElem, BElem);
			if (Result <= 0)
				return !bDescendingOrder;
			else
				return bDescendingOrder;
		}
	);
// SOLOAS-COMPAT-END
                                                                                          
}


void FArrayOperations::SortByProperty(FScriptArray& Arr, asCObjectType* Meta, const FName& PropertyName, bool bDescendingOrder)
{
#if AS_ITERATOR_DEBUGGING
	if (!CheckArrayIteratorDebug(Arr))
		return;
#endif

	QUICK_SCOPE_CYCLE_COUNTER(Angelscript_TArray_SortByProperty);

	auto* Ops = GetArrayOperations(Meta);

#if AS_REFERENCE_DEBUGGING
	InvalidateReferencesToArray(Arr, Ops);
#endif

	UStruct* ElementStruct = nullptr;
	bool bDerefPointer = false;

	if (Ops->bIsObjectPointer)
	{
		ElementStruct = Ops->Type.GetClass();
		bDerefPointer = true;
	}
	else
	{
		ElementStruct = Ops->Type.GetUnrealStruct();
		bDerefPointer = false;
	}

	if (ElementStruct == nullptr)
	{
		FAngelscriptManager::Throw("Invalid array element type to sort by property. Only structs and UObjects can be sorted by property.");
		return;
	}

	FProperty* Property = ElementStruct->FindPropertyByName(PropertyName);
	if (Property == nullptr)
	{
		FAngelscriptManager::Throw("Could not find property to sort by in struct/class. Property must be a UPROPERTY()");
		return;
	}

	int PropertyOffset = Property->GetOffset_ForUFunction();
	FScriptArraySortIterator Iterator(Arr, 0, Ops->NumBytesPerElement);

	auto PerformSort = [&]<typename NativeType>()
	{
		                                                                                            
// SOLOAS-COMPAT-BEGIN(<5.8) UE 5.7 IntroSort accepts pointers only [test: ASRegression]
		SoloASBridge::Compat::IntroSort(
			Iterator,
			Arr.Num(),
			FIdentityFunctor(),
			[&](FScriptArraySortIterator A, FScriptArraySortIterator B) -> bool
			{
				void* AElem = A.GetElementPtr();
				void* BElem = B.GetElementPtr();

				if (bDerefPointer)
				{
					AElem = *(void**)AElem;
					BElem = *(void**)BElem;

					if (AElem == nullptr)
						return !bDescendingOrder;
					else if (BElem == nullptr)
						return bDescendingOrder;
				}

				return (*(NativeType*)((SIZE_T)AElem + PropertyOffset) < *(NativeType*)((SIZE_T)BElem + PropertyOffset)) != bDescendingOrder;
			}
		);
// SOLOAS-COMPAT-END
                                                                                          
	};

	if (Property->IsA<FDoubleProperty>())
		PerformSort.template operator()<double>();
	else if (Property->IsA<FByteProperty>() || Property->IsA<FEnumProperty>())
		PerformSort.template operator()<uint8>();
	else if (Property->IsA<FIntProperty>())
		PerformSort.template operator()<int32>();
	else if (Property->IsA<FFloatProperty>())
		PerformSort.template operator()<float>();
	else if (Property->IsA<FInt64Property>())
		PerformSort.template operator()<int64>();
	else if (Property->IsA<FUInt32Property>())
		PerformSort.template operator()<uint32>();
	else if (Property->IsA<FUInt64Property>())
		PerformSort.template operator()<uint64>();
	else if (Property->IsA<FInt16Property>())
		PerformSort.template operator()<int16>();
	else if (Property->IsA<FInt8Property>())
		PerformSort.template operator()<int8>();
	else if (Property->IsA<FUInt16Property>())
		PerformSort.template operator()<uint16>();
	else
		FAngelscriptManager::Throw("Property to sort by must be a numeric primitive or enum");
}

void FArrayOperations::Shrink(FScriptArray& Arr, asCObjectType* Meta)
{
	auto* Ops = GetArrayOperations(Meta);
	return Arr.Shrink(Ops->NumBytesPerElement, Ops->Alignment);
}

struct FAngelscriptArrayIteratorType : public FAngelscriptType
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override
	{
		return TEXT("TArrayIterator");
	}

	virtual bool CanQueryPropertyType() const override { return false; }

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		OutCppForm.TemplateObjectForm = TEXT("FArrayIterator");
		return true;
	}
};

struct FAngelscriptArrayConstIteratorType : public FAngelscriptType
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override
	{
		return TEXT("TArrayConstIterator");
	}

	virtual bool CanQueryPropertyType() const override { return false; }

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		OutCppForm.TemplateObjectForm = TEXT("FArrayIterator");
		return true;
	}
};

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_TArray(FAngelscriptBinds::EOrder::Early, []
{
	FBindFlags Flags;
	Flags.bTemplate = true;
	Flags.TemplateType = "<T>";
	Flags.ExtraFlags = asOBJ_TEMPLATE_SUBTYPE_COVARIANT;

	auto TArray_ = FAngelscriptBinds::ValueClass<FScriptArray>("TArray<class T>", Flags);
	TArray_.Constructor("void f()", FUNC_TRIVIAL(FArrayOperations::Construct));
	FAngelscriptType::ArrayTemplateTypeInfo = TArray_.GetTypeInfo();

	TArray_.Destructor("void f()", FUNC_NOJIT(FArrayOperations::Destruct));
	SCRIPT_NATIVE_TEMPLATED_CALL(TArray_, "FArrayOperations::Destruct", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.TemplateCallback("bool f(int&in Type, int&out ErrorMessage)",
	[](asITypeInfo* TemplateType, asCString* ErrorMessage) -> bool
	{
		// Allow generic template subtypes
		if (TemplateType->GetSubType(0) && (TemplateType->GetSubType(0)->GetFlags() & asOBJ_TEMPLATE_SUBTYPE) != 0)
			return true;

		return ValidateArrayOperations(TemplateType, ErrorMessage) != nullptr;
	});

	TArray_.Method("T& opIndex(int __any_implicit_integer Index) no_discard", FUNC_NOJIT(FArrayOperations::OpIndex));
	SCRIPT_NATIVE_TARRAY_INDEX(TArray_);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("const T& opIndex(int __any_implicit_integer Index) const no_discard", FUNC_NOJIT(FArrayOperations::OpIndex));
	SCRIPT_NATIVE_TARRAY_INDEX(TArray_);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("TArray<T>& opAssign(const TArray<T>& Other)", FUNC_NOJIT(FArrayOperations::OpAssign));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOPY(TArray_, "FArrayOperations::OpAssign", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("bool opEquals(const TArray<T>& Other) const", FUNC_NOJIT(FArrayOperations::OpEquals));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOMPARE(TArray_, "FArrayOperations::OpEquals", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void Add(const T&in Value)", FUNC_NOJIT(FArrayOperations::Add));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOPY(TArray_, "FArrayOperations::Add", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void Append(const TArray<T>& Other)", FUNC_NOJIT(FArrayOperations::Append));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOPY(TArray_, "FArrayOperations::Append", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void Shuffle()", FUNC(FArrayOperations::Shuffle));
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void Swap(int32 __any_implicit_integer FirstIndexToSwap, int32 __any_implicit_integer SecondIndexToSwap)", FUNC_NOJIT(FArrayOperations::Swap));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOPY(TArray_, "FArrayOperations::Swap", true);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Swap the element at index FirstIndexToSwap with the element at index SecondIndexToSwap.\n")

	TArray_.Method("void MoveAssignFrom(TArray<T>& OtherArray)", FUNC_NOJIT(FArrayOperations::MoveAssignFrom));
	SCRIPT_NATIVE_TEMPLATED_CALL(TArray_, "FArrayOperations::MoveAssignFrom", true);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION(
		"Perform a move-assign from the passed in array into this array.\n"
		"The passed in array will be emptied in the process as its memory is moved over.");

	TArray_.Method("bool IsValidIndex(int32 __any_implicit_integer Index) const", FUNC_TRIVIAL(FArrayOperations::IsValidIndex));

	TArray_.Method("const T& Last(int32 __any_implicit_integer IndexFromEnd = 0) const no_discard", FUNC_NOJIT(FArrayOperations::Last));
	SCRIPT_NATIVE_TEMPLATED_CALL(TArray_, "FArrayOperations::Last", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("T& Last(int32 __any_implicit_integer IndexFromEnd = 0) no_discard", FUNC_NOJIT(FArrayOperations::Last));
	SCRIPT_NATIVE_TEMPLATED_CALL(TArray_, "FArrayOperations::Last", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void Insert(const T&in Value, int32 __any_implicit_integer Index = 0)", FUNC_NOJIT(FArrayOperations::Insert));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOPY(TArray_, "FArrayOperations::Insert", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	
	TArray_.Method("bool AddUnique(const T&in Value)", FUNC_NOJIT(FArrayOperations::AddUnique));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOPY_NEEDSCOMPARE(TArray_, "FArrayOperations::AddUnique", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION(
		"Adds a value to the array only if the array does not already contain that value, preventing duplicates.\n"
		"Returns true if the value was added to the array, false if it was already contained.");

	TArray_.Method("void Empty(int32 __any_implicit_integer ReservedSize = 0)", FUNC_NOJIT(FArrayOperations::Empty));
	SCRIPT_NATIVE_TEMPLATED_CALL(TArray_, "FArrayOperations::Empty", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void Reset(int32 __any_implicit_integer ReservedSize = 0)", FUNC_NOJIT(FArrayOperations::Reset));
	SCRIPT_NATIVE_TEMPLATED_CALL(TArray_, "FArrayOperations::Reset", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void Reserve(int32 __any_implicit_integer ReservedSize = 0)", FUNC_NOJIT(FArrayOperations::Reserve));
	SCRIPT_NATIVE_TEMPLATED_CALL(TArray_, "FArrayOperations::Reserve", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void SetNum(int32 __any_implicit_integer NewNum = 0)", FUNC(FArrayOperations::SetNum));
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void Copy(const TArray<T>& SourceArray, int32 __any_implicit_integer SourceIndex, int32 __any_implicit_integer Count, int __any_implicit_integer TargetIndex = 0)", FUNC(FArrayOperations::Copy));
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void SetNumZeroed(int32 __any_implicit_integer NewNum = 0)", FUNC(FArrayOperations::SetNumZeroed));
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("int32 FindIndex(const T&in if_handle_then_const Value) const no_discard", FUNC_NOJIT(FArrayOperations::FindIndex));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOMPARE(TArray_, "FArrayOperations::FindIndex", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION(
		"Find the first index that contains an element with the given value.\n"
		"If no element matches the value, it will return -1.");

	TArray_.Method("bool Contains(const T&in if_handle_then_const Value) const no_discard", FUNC_NOJIT(FArrayOperations::Contains));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOMPARE(TArray_, "FArrayOperations::Contains", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Whether the array contains any instances of the specified value.");

	TArray_.Method("int RemoveSingle(const T&in if_handle_then_const Value)", FUNC_NOJIT(FArrayOperations::RemoveSingle));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOMPARE(TArray_, "FArrayOperations::RemoveSingle", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Remove only the first instance of the specified value from the array. Returns the amount of values that were removed.");

	TArray_.Method("int Remove(const T&in if_handle_then_const Value)", FUNC_NOJIT(FArrayOperations::Remove));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOMPARE(TArray_, "FArrayOperations::Remove", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Remove all instances of the specified value from the array. Returns the amount of values that were removed.");

	TArray_.Method("int RemoveSingleSwap(const T&in if_handle_then_const Value, bool bAllowShrinking = true)", FUNC_NOJIT(FArrayOperations::RemoveSingleSwap));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOMPARE(TArray_, "FArrayOperations::RemoveSingleSwap", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Remove only the first instance of the specified value from the array, swapping it with the last value in the array to prevent array reallocation. Returns the amount of values that were removed.");
	
	TArray_.Method("int RemoveSwap(const T&in if_handle_then_const Value, bool bAllowShrinking = true)", FUNC_NOJIT(FArrayOperations::RemoveSwap));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOMPARE(TArray_, "FArrayOperations::RemoveSwap", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Remove all instances of the specified value from the array, swapping them with the last value in the array to prevent array reallocation. Returns the amount of values that were removed.");

	TArray_.Method("void RemoveAt(int32 __any_implicit_integer Index)", FUNC_NOJIT(FArrayOperations::RemoveAt));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOPY(TArray_, "FArrayOperations::RemoveAt", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void RemoveAtSwap(int32 __any_implicit_integer Index, bool bAllowShrinking = true)", FUNC_NOJIT(FArrayOperations::RemoveAtSwap));
	SCRIPT_NATIVE_TEMPLATED_CALL_NEEDSCOPY(TArray_, "FArrayOperations::RemoveAtSwap", false);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void Sort(bool bDescendingOrder = false)", FUNC(FArrayOperations::Sort));
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("void SortByProperty(const FName& PropertyName, bool bDescendingOrder = false)", FUNC(FArrayOperations::SortByProperty));
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION(
		"Sort the array by the value of a property of its elements. Only works on arrays of structs or UObjects.\n"
		"The specified property must be a numeric primitive or enum, and must be declared as a UPROPERTY().");

	TArray_.Method("int Num() const", FUNC_TRIVIAL(FArrayOperations::Num));
	TArray_.Method("int Max() const", FUNC_TRIVIAL(FArrayOperations::Max));

	TArray_.Method("int64 GetAllocatedSize() const", FUNC_NOJIT(FArrayOperations::GetAllocatedSize));
	SCRIPT_NATIVE_TEMPLATED_CALL(TArray_, "FArrayOperations::GetAllocatedSize", true);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	TArray_.Method("bool IsEmpty() const", FUNC_TRIVIAL(FArrayOperations::IsEmpty));
	TArray_.Method("int GetSlack() const", FUNC_TRIVIAL(FArrayOperations::GetSlack));

	TArray_.Method("void Shrink()", FUNC_NOJIT(FArrayOperations::Shrink));
	SCRIPT_NATIVE_TEMPLATED_CALL(TArray_, "FArrayOperations::Shrink", true);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	auto ArrayType = new FAngelscriptArrayType();
	FAngelscriptType::Register(TArray_, ArrayType);
	FAngelscriptType::RegisterTypeFinder([ArrayType](FProperty* Property, FAngelscriptTypeUsage& Usage) -> bool
	{
		FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property);
		if (ArrayProp == nullptr)
			return false;

		FAngelscriptTypeUsage InnerUsage = FAngelscriptTypeUsage::FromProperty(ArrayProp->Inner);
		if (!InnerUsage.IsValid())
			return false;

		Usage.Type = ArrayType;
		Usage.SubTypes.Add(InnerUsage);
		return true;
	});

	FBindFlags ItFlags;
	ItFlags.bTemplate = true;
	ItFlags.TemplateType = "<T>";

	auto TArrayIterator_ = FAngelscriptBinds::ValueClass<FArrayIterator>("TArrayIterator<class T>", ItFlags);
#if AS_ITERATOR_DEBUGGING
	TArrayIterator_.Destructor("void f()", FUNC_NOJIT(FArrayIterator::Destruct));
#endif

	FAngelscriptType::Register(TArrayIterator_, new FAngelscriptArrayIteratorType());

	TArrayIterator_.Constructor("void f(const TArrayIterator<T>& Other)", FUNC_NOJIT(FArrayIterator::CopyConstruct));
	TArrayIterator_.Method("TArrayIterator<T>& opAssign(const TArrayIterator<T>& Other)", FUNC_NOJIT(FArrayIterator::Assignment));
	TArrayIterator_.Property("bool CanProceed", &FArrayIterator::bCanProceed);

	TArrayIterator_.Method("T& Proceed()", FUNC_NOJIT(FArrayIterator::Proceed));
	SCRIPT_NATIVE_TARRAY_ITERATOR_PROCEED(TArrayIterator_);

	TArrayIterator_.Method("T& Iterate()", FUNC_NOJIT(FArrayIterator::Iterate));
	SCRIPT_NATIVE_TARRAY_ITERATOR_ITERATE(TArrayIterator_);

	auto TArrayConstIterator_ = FAngelscriptBinds::ValueClass<FArrayIterator>("TArrayConstIterator<class T>", ItFlags);
#if AS_ITERATOR_DEBUGGING
	TArrayConstIterator_.Destructor("void f()", FUNC_NOJIT(FArrayIterator::Destruct));
#endif

	FAngelscriptType::Register(TArrayConstIterator_, new FAngelscriptArrayConstIteratorType());

	TArrayConstIterator_.Constructor("void f(const TArrayConstIterator<T>& Other)", FUNC_NOJIT(FArrayIterator::CopyConstruct));
	TArrayConstIterator_.Method("TArrayConstIterator<T>& opAssign(const TArrayConstIterator<T>& Other)", FUNC_NOJIT(FArrayIterator::Assignment));
	TArrayConstIterator_.Property("bool CanProceed", &FArrayIterator::bCanProceed);

	TArrayConstIterator_.Method("const T& Proceed()", FUNC_NOJIT(FArrayIterator::Proceed));
	SCRIPT_NATIVE_TARRAY_ITERATOR_PROCEED(TArrayConstIterator_);

	TArrayConstIterator_.Method("const T& Iterate()", FUNC_NOJIT(FArrayIterator::Iterate));
	SCRIPT_NATIVE_TARRAY_ITERATOR_ITERATE(TArrayConstIterator_);

	TArray_.Method("TArrayIterator<T> Iterator()", FUNC_NOJIT(FArrayIterator::Create));
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_NATIVE_TARRAY_ITERATOR_CREATE(TArray_);

	TArray_.Method("TArrayConstIterator<T> Iterator() const", FUNC_NOJIT(FArrayIterator::Create));
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_NATIVE_TARRAY_ITERATOR_CREATE(TArray_);
});

void FArrayIterator::CopyConstruct(FArrayIterator& Iterator, const FArrayIterator& Other)
{
#if AS_ITERATOR_DEBUGGING
	if (Other.Array != nullptr)
		GArraysBeingIterated.Add(Other.Array);
#endif

	Iterator = Other;
}

FArrayIterator& FArrayIterator::Assignment(const FArrayIterator& Other)
{
#if AS_ITERATOR_DEBUGGING
	if (Array != nullptr)
		GArraysBeingIterated.RemoveSingle(Array);
	if (Other.Array != nullptr)
		GArraysBeingIterated.Add(Other.Array);
#endif

	*this = Other;
	return *this;
}

void FArrayIterator::Destruct(FArrayIterator& Iterator)
{
	// OBS: This does not get bound at all when iterator debugging is turned off,
	// so don't use it for anything else.
#if AS_ITERATOR_DEBUGGING
	if (Iterator.Array != nullptr)
		GArraysBeingIterated.RemoveSingle(Iterator.Array);
#endif
}

FArrayIterator FArrayIterator::Create(FScriptArray& Array, asCObjectType* Meta)
{
	auto* Ops = FArrayOperations::GetArrayOperations(Meta);

	FArrayIterator It;
	It.Array = &Array;
	It.Stride = (uint32)Ops->NumBytesPerElement;
	It.Index = 0;
	It.bCanProceed = Array.Num() > 0;

#if AS_ITERATOR_DEBUGGING
	GArraysBeingIterated.Add(&Array);
#endif

	return It;
}

void* FArrayIterator::Proceed()
{
	uint32 Num = (uint32)Array->Num();
	if (Index >= Num)
	{
		FAngelscriptManager::Throw("Iterator out of bounds.");
		return nullptr;
	}

	uint32 RetIndex = Index;
	Index += 1;
	bCanProceed = Index < Num;

	return (void*)((SIZE_T)Array->GetData() + ((SIZE_T)Stride * RetIndex));
}

void* FArrayIterator::Iterate()
{
	uint32 Num = (uint32)Array->Num();
	if (Index >= Num)
		return nullptr;

	uint32 RetIndex = Index;
	Index += 1;

	return (void*)((SIZE_T)Array->GetData() + ((SIZE_T)Stride * RetIndex));
}

void FArrayIterator::AddArrayToIteratorDebugging(void* Array)
{
#if AS_ITERATOR_DEBUGGING
	GArraysBeingIterated.Add(Array);
#endif
}

void FArrayIterator::VerifyArrayIteratorDebuggingModification(void* Array)
{
#if AS_ITERATOR_DEBUGGING
	if (GArraysBeingIterated.Contains(Array))
	{
		FAngelscriptManager::Throw("TArray is being modified during for loop iteration");
	}
#endif
}

asCScriptFunction* GetCompareFunction(asCTypeInfo* Type, bool bIsObjectPointer)
{
	auto* ObjectType = CastToObjectType(Type);
	if (ObjectType == nullptr)
		return nullptr;
	if (ObjectType->GetFirstMethod("opCmp") == nullptr)
		return nullptr;

	const FString MutableParam = TEXT("{0}");
	const FString ConstRefParam = TEXT("const {0}&");

	const FString ParamType = bIsObjectPointer ? MutableParam : ConstRefParam;
	const FString Parameter = FString::Format(*ParamType, { ANSI_TO_TCHAR(Type->GetName()) });
	const FString CmpDecl = FString::Format(TEXT("int opCmp({0} Other) const"), { Parameter });
	return (asCScriptFunction*)ObjectType->GetMethodByDecl(TCHAR_TO_ANSI(*CmpDecl));
}

FArrayOperations* ValidateArrayOperations(asITypeInfo* TemplateType, asCString* ErrorMessage)
{
	FArrayOperations* Ops = (FArrayOperations*)TemplateType->GetUserData();
	if (Ops != nullptr)
	{
		return Ops->bValid ? Ops : nullptr;
	}

	int32 SubTypeId = TemplateType->GetSubTypeId(0);
	auto Type = FAngelscriptTypeUsage::FromTypeId(SubTypeId);

	if (!Type.IsValid())
	{
		if (ErrorMessage != nullptr)
			*ErrorMessage = "Subtype is not valid for array element";
		return nullptr;
	}

	// We don't allow containers of templated types,
	if (!Type.CanBeTemplateSubType())
	{
		if (ErrorMessage != nullptr)
			*ErrorMessage = "Containers cannot be nested in other containers";
		return nullptr;
	}
		
	Ops = new FArrayOperations();
	TemplateType->SetUserData(Ops);

	if (!(Type.CanConstruct() && Type.CanDestruct() && Type.CanCopy()))
	{
		if (ErrorMessage != nullptr)
			*ErrorMessage = "Subtype cannot be constructed or copied";
		return nullptr;
	}
	
	Ops->NumBytesPerElement = Type.GetValueSize();
	Ops->Alignment = Type.GetValueAlignment();
	Ops->Type = Type;
	Ops->bIsObjectPointer = Type.IsObjectPointer();
	Ops->bNeedConstruct = !Ops->bIsObjectPointer && Type.NeedConstruct();
	Ops->bNeedDestruct = Type.NeedDestruct();
	Ops->bNeedCopy = Type.NeedCopy();
	Ops->bCanCompare = Type.CanCompare();

	Ops->bValid = Ops->NumBytesPerElement > 0;

	if (!Ops->bValid)
	{
		if (ErrorMessage != nullptr)
			*ErrorMessage = "Subtype is an empty struct";
		return nullptr;
	}
	
	if (asITypeInfo* SubType = TemplateType->GetSubType())
	{
		Ops->CompareFunction = GetCompareFunction((asCTypeInfo*)SubType, Type.IsObjectPointer());
		if (Ops->CompareFunction != nullptr)
			Ops->CompareFunction->isInUse = true;
	}
	
	return Ops;
}
