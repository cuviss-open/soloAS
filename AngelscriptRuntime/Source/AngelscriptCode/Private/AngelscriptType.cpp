
#include "AngelscriptType.h"
                                                                                                    
                                                                                                             
#include "Misc/EngineVersionComparison.h"
// SOLOAS-COMPAT-END
                                                                                                  

#include "AngelscriptBinds.h"
                                                                                              
#include "AngelscriptCoreAdmissionInternal.h"
                                                                                            
#include "AngelscriptManager.h"

#include "ClassGenerator/ASClass.h"
#include "ClassGenerator/ASStruct.h"
#include "Binds/Helper_AngelscriptArguments.h"

#include "UObject/UnrealType.h"

#include "AngelscriptInclude.h"
#include "AngelscriptSettings.h"

#include "StartAngelscriptHeaders.h"
#include "as_context.h"
#include "as_datatype.h"
#include "as_objecttype.h"
#include "as_scriptengine.h"
#include "EndAngelscriptHeaders.h"

void* FAngelscriptType::TAG_UserData_Delegate = (void*)(SIZE_T*)0x1;
void* FAngelscriptType::TAG_UserData_Multicast_Delegate = (void*)(SIZE_T*)0x2;

FAngelscriptType* FAngelscriptType::TYPE_UObject = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_UStruct = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_UEnum = nullptr;

FAngelscriptType* FAngelscriptType::TYPE_WeakObjectPtr = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_TObjectPtr = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_TSubclassOf = nullptr;

FAngelscriptType* FAngelscriptType::TYPE_bool = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_int8 = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_int16 = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_int32 = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_int64 = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_uint8 = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_uint16 = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_uint32 = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_uint64 = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_float32 = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_float64 = nullptr;

FAngelscriptType* FAngelscriptType::TYPE_Delegate = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_MulticastDelegate = nullptr;
FAngelscriptType* FAngelscriptType::TYPE_SparseDelegate = nullptr;

FAngelscriptType* FAngelscriptType::TYPE_FloatParamExtendedToDouble = nullptr;

class asITypeInfo* FAngelscriptType::ArrayTemplateTypeInfo = nullptr;
class asITypeInfo* FAngelscriptType::DelegateTypeInfo = nullptr;
class asITypeInfo* FAngelscriptType::MulticastTypeInfo = nullptr;

                                                                                                   
#include "AngelscriptOptionalProviders.h"
#include "AngelscriptExecutionQuiescence.h"
#include "UObject/GarbageCollection.h"
                                                                                                 
FString FAngelscriptType::GetBoundClassName(UClass* Class)
{
                                                                                                   
    if (Class->HasAnyClassFlags(CLASS_CompiledFromBlueprint) && !Class->HasAnyClassFlags(CLASS_Native))
    {
        FString Name;
        if (AngelscriptCoreExtensionPoints::Private::TryGetBlueprintCarrierName(Class, Name)) return Name;
    }
                                                                                                 
	FString Name = Class->GetPrefixCPP();
	Name += Class->GetName();
	return Name;
}

struct FAngelscriptTypeDatabase
{
                                                                                                                  
                                                                                                               
#if UE_VERSION_OLDER_THAN(5, 8, 0)
	TMap<asCTypeInfo*, FAngelscriptType*> RegisteredTypesByTypeInfo;
#else
	TCompactMap<asCTypeInfo*, FAngelscriptType*> RegisteredTypesByTypeInfo;
#endif
// SOLOAS-COMPAT-END
                                                                                                                
	TArray<FAngelscriptType::FTypeFinder> TypeFinders;
	TArray<FAngelscriptType*> TypesImplementingProperties;
	TArray<FAngelscriptType*> TypesImplementingUStructs;

	static FAngelscriptTypeDatabase& Get()
	{
		static FAngelscriptTypeDatabase Database;
		return Database;
	}
};

void FAngelscriptType::RegisterTypeFinder(FTypeFinder Finder)
{
	auto& Database = FAngelscriptTypeDatabase::Get();
	Database.TypeFinders.Add(Finder);
}

const TArray<FAngelscriptType*>& FAngelscriptType::GetCustomTypesImplementingUStructs()
{
	return FAngelscriptTypeDatabase::Get().TypesImplementingUStructs;
}

void FAngelscriptType::Register(FAngelscriptBinds& Binds, FAngelscriptType* Type)
{
	auto& Database = FAngelscriptTypeDatabase::Get();

	asCTypeInfo* TypeInfo = (asCTypeInfo*)Binds.GetTypeInfo();
	if (TypeInfo != nullptr)
		Database.RegisteredTypesByTypeInfo.Add(TypeInfo, Type);

	if (Type->CanQueryPropertyType())
	{
		Database.TypesImplementingProperties.Add(Type);
	}

	if (Type->GetUnrealStruct(FAngelscriptTypeUsage()) != nullptr)
	{
		Database.TypesImplementingUStructs.Add(Type);
	}
}

                                                                                                   
bool FAngelscriptType::ReindexBlueprintCarrierView(FAngelscriptType* Type, asITypeInfo* Info,
    UClass* PreviousClass, UClass* ReplacementClass, FString& Diagnostic, bool& bBusy)
{
    bBusy = false;
    if (!IsInGameThread() || !IsAngelscriptExecutionWriterHeldByCurrentThread())
    { Diagnostic = TEXT("Blueprint view replacement requires the execution writer."); bBusy = true; return false; }
    FAngelscriptTypeUsage ViewUsage;
    ViewUsage.Type = Type;
    ViewUsage.ScriptType = static_cast<asCTypeInfo*>(Info);
    const asITypeInfo* PreviousType = GetDirectAngelscriptClassScriptType(PreviousClass);
    const asITypeInfo* ReplacementType = GetDirectAngelscriptClassScriptType(ReplacementClass);
    if (!IsInGameThread() || IsGarbageCollecting() || !Type || !Info || !PreviousClass || !ReplacementClass
        || PreviousType != Info || (ReplacementType != nullptr && ReplacementType != Info)
        || Type->GetClass(ViewUsage) != PreviousClass
        || (Info->GetUserData() != PreviousClass && Info->GetUserData() != ReplacementClass)
        || Info->GetEngine() != FAngelscriptManager::Get().GetScriptEngine()
        || !PreviousClass->HasAnyClassFlags(CLASS_CompiledFromBlueprint)
        || PreviousClass->HasAnyClassFlags(CLASS_Native)
        || !ReplacementClass->HasAnyClassFlags(CLASS_CompiledFromBlueprint)
        || ReplacementClass->HasAnyClassFlags(CLASS_Native | CLASS_NewerVersionExists)
        || PreviousClass->GetClass() != ReplacementClass->GetClass()
        || Info->GetSize() != static_cast<asUINT>(ReplacementClass->GetStructureSize()))
    { Diagnostic = TEXT("Blueprint view replacement identity or layout differs; restart the script VM."); return false; }
    // This VM returns null for both successful and refused SetUserData calls.
    // Confirm the postcondition before publishing either index or view identity.
    void* Result = Info->SetUserData(ReplacementClass);
    checkf(Result == nullptr, TEXT("Unexpected type userdata result from the current VM."));
    if (Info->GetUserData() != ReplacementClass)
    { Diagnostic = TEXT("Blueprint view userdata update is busy."); bBusy = true; return false; }
    if (PreviousClass != ReplacementClass)
    {
        ClearAngelscriptClassScriptType(PreviousClass, Info);
        SetAngelscriptClassScriptType(ReplacementClass, Info);
    }
    return true;
}
                                                                                                 

void FAngelscriptType::RegisterWithoutTypeInfo(FAngelscriptType* Type)
{
	auto& Database = FAngelscriptTypeDatabase::Get();

	if (Type->CanQueryPropertyType())
	{
		Database.TypesImplementingProperties.Add(Type);
	}

	if (Type->GetUnrealStruct(FAngelscriptTypeUsage()) != nullptr)
	{
		Database.TypesImplementingUStructs.Add(Type);
	}
}

FString FAngelscriptType::GetAngelscriptDeclaration(const FAngelscriptTypeUsage& Usage, EAngelscriptDeclarationMode Mode) const
{
	FString Decl = GetAngelscriptTypeName(Usage);
	if (Usage.SubTypes.Num() != 0)
	{
		Decl += TEXT("<");
		for(int32 i = 0, Num = Usage.SubTypes.Num(); i < Num; ++i)
		{
			if (i != 0)
				Decl += TEXT(", ");

			EAngelscriptDeclarationMode InnerMode = Mode;
			if (Mode == EAngelscriptDeclarationMode::MemberVariable)
				InnerMode = EAngelscriptDeclarationMode::MemberVariable_InContainer;

			Decl += Usage.SubTypes[i].GetAngelscriptDeclaration(InnerMode);
		}
		Decl += TEXT(">");
	}
	return Decl;
}

FString FAngelscriptTypeUsage::GetAngelscriptDeclaration(FAngelscriptType::EAngelscriptDeclarationMode Mode) const
{
	if (Type == nullptr)
		return TEXT("void");

	FString Decl;
	if (bIsConst)
		Decl += TEXT("const ");
	Decl += Type->GetAngelscriptDeclaration(*this, Mode);
	if (bIsReference)
		Decl += TEXT("&");
	return Decl;
}

UClass* FAngelscriptTypeUsage::GetClass() const
{
	if (Type == nullptr)
		return nullptr;

	UClass* Class = Type->GetClass(*this);
	if (Class != nullptr)
		return Class;

	return nullptr;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromProperty(FProperty* Property)
{
	FAngelscriptTypeUsage Usage;

	// Query any Type Finders that were registered for a type
	auto& Database = FAngelscriptTypeDatabase::Get();
	for (auto TypeFinder : Database.TypeFinders)
	{
		if (TypeFinder(Property, Usage))
			break;
	}

	if (!Usage.IsValid())
	{
		for (auto Type : Database.TypesImplementingProperties)
		{
			if (Type->MatchesProperty(Usage, Property, FAngelscriptType::EPropertyMatchType::TypeFinder))
			{
				Usage.Type = Type;
				break;
			}
		}
	}

                                                                                                                                     
#if 0
                                                                                                                                   
	if (Property->HasAnyPropertyFlags(CPF_ConstParm) || (Property->AngelscriptPropertyFlags & APF_CppConst) != 0)
		Usage.bIsConst = true;

	if ((Property->AngelscriptPropertyFlags & APF_RuntimeGenerated) != 0)
	{
		if (Property->HasAnyPropertyFlags(CPF_ReferenceParm))
			Usage.bIsReference = true;
	}
	else
	{
		// C++ Properties ignore CPF_ReferenceParm and use the C++ declaration instead, because some functions have it set incorrectly
		if ((Property->AngelscriptPropertyFlags & APF_CppRef) != 0)
			Usage.bIsReference = true;
	}
                                                                                                                                
#endif
	const EAngelscriptPropertyTrait PropertyTraits = GetAngelscriptPropertyTraits(Property);
	if (Property->HasAnyPropertyFlags(CPF_ConstParm)
		|| EnumHasAnyFlags(PropertyTraits, EAngelscriptPropertyTrait::CppConst))
	{
		Usage.bIsConst = true;
	}

	if (EnumHasAnyFlags(PropertyTraits, EAngelscriptPropertyTrait::RuntimeGenerated))
	{
		if (Property->HasAnyPropertyFlags(CPF_ReferenceParm))
			Usage.bIsReference = true;
	}
	else if (EnumHasAnyFlags(PropertyTraits, EAngelscriptPropertyTrait::CppRef))
	{
		Usage.bIsReference = true;
	}
                                                                                                                              

	return Usage;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromProperty(class asITypeInfo* ScriptType, int32 PropertyIndex)
{
	int TypeId;
	ScriptType->GetProperty(PropertyIndex, nullptr, &TypeId);

	return FAngelscriptTypeUsage::FromTypeId(TypeId);
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromReturn(asIScriptFunction* Function)
{
	asDWORD ReturnFlags;
	int TypeId = Function->GetReturnTypeId(&ReturnFlags);

	auto Type = FAngelscriptTypeUsage::FromTypeId(TypeId);
	Type.bIsReference = (ReturnFlags & asTM_INOUTREF) != 0;
	Type.bIsConst = (ReturnFlags & asTM_CONST) != 0;
	return Type;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromDataType(const asCDataType& DataType)
{
	int32 TypeId = ((asCScriptEngine*)FAngelscriptManager::Get().Engine)->GetTypeIdFromDataType(DataType);

	auto Type = FAngelscriptTypeUsage::FromTypeId(TypeId);
	Type.bIsReference = DataType.IsReference();
	Type.bIsConst = DataType.IsObjectConst();
	return Type;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromClass(UClass* Class)
{
	if (Class == nullptr)
		return FAngelscriptTypeUsage();

	FAngelscriptTypeUsage Usage;
	Usage.Type = FAngelscriptType::TYPE_UObject;

	UClass* CheckClass = Class;
#if WITH_EDITORONLY_DATA
	if (Cast<UASClass>(Class) != nullptr || Class->ClassGeneratedBy != nullptr)
#else
	if (Cast<UASClass>(Class) != nullptr)
#endif
		CheckClass = Class->GetAuthoritativeClass();
                                                                                                                                 
	asITypeInfo* ScriptType = GetDirectAngelscriptClassScriptType(CheckClass);
	if (ScriptType == nullptr)
		ScriptType = GetAngelscriptClassScriptType(CheckClass);
	if (ScriptType == nullptr)
                                                                                                                               
		return FAngelscriptTypeUsage();

                                                                                                                                      
	Usage.ScriptType = (asCTypeInfo*)ScriptType;
                                                                                                                                    
	return Usage;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromEnum(UEnum* Enum)
{
	FAngelscriptTypeUsage Usage;
	Usage.Type = FAngelscriptType::TYPE_UEnum;

	asCTypeInfo* BoundScriptType = FAngelscriptManager::Get().BoundTypesForUnrealReflection.FindRef(Enum);
	if (BoundScriptType == nullptr)
		return FAngelscriptTypeUsage();

	Usage.ScriptType = BoundScriptType;
	return Usage;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromStruct(UScriptStruct* Struct)
{
	FAngelscriptTypeUsage Usage;
	Usage.Type = FAngelscriptType::TYPE_UStruct;

	UASStruct* ASStruct = Cast<UASStruct>(Struct);
	if (ASStruct != nullptr)
		ASStruct = ASStruct->ResolveNewestStruct();
	if (ASStruct != nullptr)
	{
		if (!ensure(ASStruct->ScriptType != nullptr))
			return FAngelscriptTypeUsage();
		Usage.ScriptType = (asCTypeInfo*)ASStruct->ScriptType;
		return Usage;
	}
	else
	{
		asCTypeInfo* BoundScriptType = FAngelscriptManager::Get().BoundTypesForUnrealReflection.FindRef(Struct);
		if (BoundScriptType == nullptr)
			return FAngelscriptTypeUsage();

		Usage.ScriptType = BoundScriptType;
		return Usage;
	}
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromDelegate(UDelegateFunction* Delegate)
{
	FAngelscriptTypeUsage Usage;
	if (Delegate->IsA<USparseDelegateFunction>())
		Usage.Type = FAngelscriptType::TYPE_SparseDelegate;
	else if (Delegate->HasAnyFunctionFlags(FUNC_MulticastDelegate))
		Usage.Type = FAngelscriptType::TYPE_MulticastDelegate;
	else
		Usage.Type = FAngelscriptType::TYPE_Delegate;

	asCTypeInfo* BoundScriptType = FAngelscriptManager::Get().BoundTypesForUnrealReflection.FindRef(Delegate);
	if (BoundScriptType == nullptr)
		return FAngelscriptTypeUsage();

	Usage.ScriptType = BoundScriptType;
	return Usage;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromParam(asIScriptFunction* Function, int32 ParamIndex)
{
	int TypeId;
	asDWORD Flags;

	Function->GetParam(ParamIndex, &TypeId, &Flags);

	auto Type = FAngelscriptTypeUsage::FromTypeId(TypeId);
	Type.bIsReference = (Flags & asTM_INOUTREF) != 0;
	Type.bIsConst = (Flags & asTM_CONST) != 0;
	return Type;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromTypeId(int32 TypeId)
{
	FAngelscriptTypeUsage Usage;

	// Look up numerical types
	switch (TypeId & asTYPEID_MASK_SEQNBR)
	{
	case asTYPEID_BOOL: Usage.Type = FAngelscriptType::TYPE_bool; break;
	case asTYPEID_INT8: Usage.Type = FAngelscriptType::TYPE_int8; break;
	case asTYPEID_INT16: Usage.Type = FAngelscriptType::TYPE_int16; break;
	case asTYPEID_INT32: Usage.Type = FAngelscriptType::TYPE_int32; break;
	case asTYPEID_INT64: Usage.Type = FAngelscriptType::TYPE_int64; break;
	case asTYPEID_UINT8: Usage.Type = FAngelscriptType::TYPE_uint8; break;
	case asTYPEID_UINT16: Usage.Type = FAngelscriptType::TYPE_uint16; break;
	case asTYPEID_UINT32: Usage.Type = FAngelscriptType::TYPE_uint32; break;
	case asTYPEID_UINT64: Usage.Type = FAngelscriptType::TYPE_uint64; break;
	case asTYPEID_FLOAT32: Usage.Type = FAngelscriptType::TYPE_float32; break;
	case asTYPEID_FLOAT64: Usage.Type = FAngelscriptType::TYPE_float64; break;
	}

	// Look up other script types
	if(Usage.Type != nullptr)
		return Usage;

	auto& Manager = FAngelscriptManager::Get();
	asCTypeInfo* ScriptType = (asCTypeInfo*)Manager.Engine->GetTypeInfoById(TypeId);
	if (ScriptType != nullptr)
	{
		void* UserData = (void*)ScriptType->plainUserData;
		if (ScriptType->flags & asOBJ_VALUE)
		{
			FAngelscriptType* CustomType = nullptr;
			if (!(ScriptType->flags & asOBJ_SCRIPT_OBJECT))
			{
				// This is a value type bound from C++. We may have a custom specified FAngelscriptType for it
				asCObjectType* TemplateBaseType = ((asCObjectType*)ScriptType)->templateBaseType;
				if (TemplateBaseType != nullptr)
					CustomType = FAngelscriptTypeDatabase::Get().RegisteredTypesByTypeInfo.FindRef(TemplateBaseType);
				else
					CustomType = FAngelscriptTypeDatabase::Get().RegisteredTypesByTypeInfo.FindRef(ScriptType);
			}

			if (CustomType != nullptr)
			{
				Usage.Type = CustomType;
				Usage.ScriptType = ScriptType;
			}
			else if (UserData == FAngelscriptType::TAG_UserData_Delegate)
			{
				Usage.Type = FAngelscriptType::TYPE_Delegate;
				Usage.ScriptType = ScriptType;
			}
			else if (UserData == FAngelscriptType::TAG_UserData_Multicast_Delegate)
			{
				Usage.Type = FAngelscriptType::TYPE_MulticastDelegate;
				Usage.ScriptType = ScriptType;
			}
			else if (UserData == nullptr)
			{
				if (ScriptType->flags & asOBJ_SCRIPT_OBJECT)
				{
					// This is a script struct that has not generated an unreal type yet
					Usage.Type = FAngelscriptType::TYPE_UStruct;
					Usage.ScriptType = ScriptType;
				}
				else
				{
					// Unknown type
					return FAngelscriptTypeUsage();
				}
			}
			else
			{
				UObject* UserObj = (UObject*)UserData;
				UDelegateFunction* DelegateSignature = Cast<UDelegateFunction>(UserObj);
				if (DelegateSignature != nullptr)
				{
					if (DelegateSignature->IsA<USparseDelegateFunction>())
					{
						Usage.Type = FAngelscriptType::TYPE_SparseDelegate;
						Usage.ScriptType = ScriptType;
					}
					else if (DelegateSignature->HasAnyFunctionFlags(FUNC_MulticastDelegate))
					{
						Usage.Type = FAngelscriptType::TYPE_MulticastDelegate;
						Usage.ScriptType = ScriptType;
					}
					else
					{
						Usage.Type = FAngelscriptType::TYPE_Delegate;
						Usage.ScriptType = ScriptType;
					}
				}
				else
				{
					Usage.Type = FAngelscriptType::TYPE_UStruct;
					Usage.ScriptType = ScriptType;
				}
			}

			// Add type usage for template subtypes
			asCObjectType* ObjectType = (asCObjectType*)ScriptType;
			for (int32 i = 0, SubTypeCount = ObjectType->templateSubTypes.GetLength(); i < SubTypeCount; ++i)
			{
				FAngelscriptTypeUsage SubTypeUsage = FAngelscriptTypeUsage::FromDataType(ObjectType->templateSubTypes[i]);
				if (!SubTypeUsage.IsValid())
				{
					Usage.Type = nullptr;
					Usage.SubTypes.Empty();
					break;
				}

				Usage.SubTypes.Add(MoveTemp(SubTypeUsage));
			}
		}
		else if (ScriptType->flags & asOBJ_ENUM)
		{
			if (ScriptType->module != nullptr || ScriptType->GetUserData() != nullptr)
			{
				Usage.Type = FAngelscriptType::TYPE_UEnum;
				Usage.ScriptType = ScriptType;
			}
		}
		else
		{
			Usage.Type = FAngelscriptType::TYPE_UObject;
			Usage.ScriptType = ScriptType;
		}
	}

	return Usage;
}

bool FAngelscriptTypeUsage::operator==(const FAngelscriptTypeUsage& Other) const
{
	return bIsReference == Other.bIsReference
		&& Type == Other.Type
		&& SubTypes == Other.SubTypes
		&& bIsConst == Other.bIsConst
		&& TypeIndex == Other.TypeIndex
		&& (Type == nullptr || Type->IsTypeEquivalent(*this, Other));
}

bool FAngelscriptTypeUsage::EqualsUnqualified(const FAngelscriptTypeUsage& Other) const
{
	if (SubTypes.Num() != Other.SubTypes.Num())
	{
		return false;
	}

	for (int i = 0; i < SubTypes.Num(); i++)
	{
		if (!SubTypes[i].EqualsUnqualified(Other.SubTypes[i]))
		{
			return false;
		}
	}

	return Type == Other.Type
		&& (Type == nullptr || Type->IsTypeEquivalent(*this, Other));
}

FString FAngelscriptTypeUsage::GetFriendlyTypeName() const
{
	if (Type == nullptr)
		return TEXT("UNKNOWN");

	if (SubTypes.Num() == 0)
	{
		return Type->GetAngelscriptTypeName(*this);
	}

	FString TypeName = Type->GetAngelscriptTypeName(*this) + "<";
	for (int i = 0; i < SubTypes.Num(); i++)
	{
		TypeName += SubTypes[i].GetFriendlyTypeName();

		if (i != SubTypes.Num() - 1)
		{
			TypeName += ", ";
		}
	}
	TypeName += ">";

	return TypeName;
}

FString FAngelscriptType::BuildFunctionDeclaration(const FAngelscriptTypeUsage& ReturnType, const FString& FunctionName, const TArray<FAngelscriptTypeUsage>& ArgumentTypes, const TArray<FString>& ArgumentNames, const TArray<FString>& ArgumentDefaults, bool bConstMethod)
{
	// Create the angelscript function declaration
	FString Declaration;
	if (ReturnType.IsValid())
		Declaration = ReturnType.GetAngelscriptDeclaration(FAngelscriptType::EAngelscriptDeclarationMode::FunctionReturnValue);
	else
		Declaration = TEXT("void");
	Declaration += TEXT(" ");
	Declaration += FunctionName;
	Declaration += TEXT("(");

	bool bAreDefaultsValid = true;
	int32 LastArgumentWithoutDefault = -1;
	TArray<FString, TInlineAllocator<5>> AngelscriptDefaultValues;
	for (int32 i = 0, Count = ArgumentTypes.Num(); i < Count; ++i)
	{
		bool bValidDefault = false;

		FString& AngelscriptDefaultValue = AngelscriptDefaultValues.Emplace_GetRef();

		// Convert unreal default value to angelscript
		if (ArgumentDefaults.IsValidIndex(i)
			&& ArgumentDefaults[i] != TEXT("-"))
		{
			if (ArgumentTypes[i].DefaultValue_UnrealToAngelscript(ArgumentDefaults[i], AngelscriptDefaultValue))
				bValidDefault = true;
		}
		else
		{
			// Fallback defaults on a per-type basis
			if (ArgumentTypes[i].DefaultValue_AngelscriptFallback(AngelscriptDefaultValue))
				bValidDefault = true;
		}

		// Remember if no default value was available
		if (!bValidDefault)
		{
			LastArgumentWithoutDefault = i;
		}
	}

	bool bFirstArgument = true;
	for(int32 i = 0, Count = ArgumentTypes.Num(); i < Count; ++i)
	{
		if (i != 0)
			Declaration += TEXT(",");

		Declaration += ArgumentTypes[i].GetAngelscriptDeclaration(FAngelscriptType::EAngelscriptDeclarationMode::FunctionArgument);
		Declaration += TEXT(" ");
                                                                                                                   
		FString ArgumentPrefix;
		FString ArgumentName = ArgumentNames[i];
		if (ArgumentName.StartsWith(TEXT("&in "), ESearchCase::CaseSensitive))
		{
			ArgumentPrefix = TEXT("&in ");
			ArgumentName = ArgumentName.RightChop(4);
		}
		else if (ArgumentName.StartsWith(TEXT("in "), ESearchCase::CaseSensitive))
		{
			ArgumentPrefix = TEXT("in ");
			ArgumentName = ArgumentName.RightChop(3);
		}

		asIScriptEngine* ScriptEngine = FAngelscriptManager::Get().Engine;
		const FTCHARToUTF8 Utf8ArgumentName(*ArgumentName);
		asUINT TokenLength = 0;
		const asETokenClass TokenClass = ScriptEngine->ParseToken(
			Utf8ArgumentName.Get(), Utf8ArgumentName.Length(), &TokenLength);
		if (TokenClass != asTC_IDENTIFIER || TokenLength != static_cast<asUINT>(Utf8ArgumentName.Length()))
		{
			ArgumentName += TEXT("_");
			while (true)
			{
				if (!ArgumentNames.Contains(ArgumentPrefix + ArgumentName))
					break;
				ArgumentName += TEXT("_");
			}
		}
		Declaration += ArgumentPrefix;
		Declaration += ArgumentName;
                                                                                                                 

		if (i > LastArgumentWithoutDefault)
		{
			if (AngelscriptDefaultValues.IsValidIndex(i)
				&& AngelscriptDefaultValues[i].Len() > 0)
			{
				Declaration += TEXT(" = ");
				Declaration += AngelscriptDefaultValues[i];
			}
		}
	}

	Declaration += TEXT(")");
	if (bConstMethod)
		Declaration += TEXT(" const");
	return Declaration;
}

bool FAngelscriptType::GetDebuggerValueFromFunction(asIScriptFunction* InScriptFunction, void* Object, FDebuggerValue& OutValue, class asITypeInfo* ContainerScriptType, UStruct* ContainerClass, const FString& PropertyAddrToSearchFor)
{
                                                                                              
    if (!AngelscriptCoreExtensionPoints::Private::AllowDebugFunction(InScriptFunction, true)) return false;
                                                                                            
	asCScriptFunction* ScriptFunction = (asCScriptFunction*)InScriptFunction;

	bool bHasWorldContext = false;
	if (Object == nullptr)
	{
		if (ScriptFunction->GetObjectType() != nullptr)
			return false;
		if (ScriptFunction->GetParamCount() == 1)
		{
			if (ScriptFunction->CompileData->hiddenArgumentIndex != 0 || ScriptFunction->CompileData->hiddenArgumentDefault != "__WorldContext")
				return false;
			else
				bHasWorldContext = true;
		}
		else if (ScriptFunction->GetParamCount() != 0)
		{
			return false;
		}
	}
	else
	{
		if (ScriptFunction->GetObjectType() == nullptr)
			return false;
		if (ScriptFunction->GetParamCount() != 0)
			return false;
	}

	// Check if the function is blacklisted for debugger evaluation
	UAngelscriptSettings* Config = FAngelscriptManager::Get().ConfigSettings;

	FString FunctionPath;
	if (ScriptFunction->GetObjectType() != nullptr)
	{
		FunctionPath = ANSI_TO_TCHAR(ScriptFunction->GetObjectType()->GetName());
		FunctionPath += TEXT(".");
	}

	FunctionPath += ANSI_TO_TCHAR(ScriptFunction->GetName());

	// Unconditional blacklist
	if (Config->DebuggerBlacklistAutomaticFunctionEvaluation.Contains(FunctionPath))
		return false;

	if (Object == nullptr || ((ScriptFunction->GetObjectType()->GetFlags() & asOBJ_REF) == 0) || ((UObject*)Object)->GetWorld() == nullptr)
	{
		// Blacklist only for objects that aren't in a valid world
		if (Config->DebuggerBlacklistAutomaticFunctionEvaluationWithoutWorldContext.Contains(FunctionPath))
			return false;
	}

	FAngelscriptTypeUsage ReturnValue = FAngelscriptTypeUsage::FromReturn(ScriptFunction);
                                                                                              
    if (!AngelscriptCoreExtensionPoints::Private::AllowDebugUsage(ReturnValue)) return false;
                                                                                            

	if (ReturnValue.IsValid() && ReturnValue.CanCopy() && ReturnValue.CanBeReturned())
	{
		FDebuggerValue TempValue;
		void* ValueAddress = TempValue.AllocateLiteral(ReturnValue);
		void* ValueRef = nullptr;

		if (ReturnValue.NeedConstruct())
			ReturnValue.ConstructValue(ValueAddress);
		else
			FMemory::Memzero(ValueAddress, ReturnValue.GetValueSize());

		{
			FAngelscriptContext Context;
			Context->Prepare(ScriptFunction);
			if (Object != nullptr)
				Context->SetObject(Object);
			if (bHasWorldContext)
				Context->SetArgObject(0, FAngelscriptManager::CurrentWorldContext);
			Context->Execute();

			if (ReturnValue.bIsReference)
			{
				ReturnValue.GetReturnValue(Context, &ValueRef);
				if (ValueRef != nullptr)
					ReturnValue.CopyValue(ValueRef, ValueAddress);
				else
					ReturnValue.ConstructValue(ValueAddress);

				// Because we copied the value into temporary memory now, the value is no longer a reference (pointer)
				// but the struct itself, so we clear the reference flag
				ReturnValue.bIsReference = false;
			}
			else
			{
				ReturnValue.GetReturnValue(Context, ValueAddress);
			}
		}

		bool bHadValue = false;
		if (ReturnValue.GetDebuggerValue(ValueAddress, TempValue))
		{
			bHadValue = true;
		}

		if (bHadValue)
		{
			auto FetchAddressForMonitoring = [&]() -> void {

				if (ValueRef != nullptr)
				{
					OutValue.NonTemporaryAddress = ValueRef;
					return;
				}

				if (PropertyAddrToSearchFor.IsEmpty())
				{
					return;
				}

				auto* ScriptType = ContainerScriptType;
				FDebuggerValue Value;
				while (ScriptType != nullptr)
				{
					int32 PropCount = ScriptType->GetPropertyCount();
					for (int32 i = 0; i < PropCount; ++i)
					{
						const char* PropName;
						int32 Offset;
						ScriptType->GetProperty(i, &PropName, nullptr, nullptr, nullptr, &Offset);

						FString Name = ANSI_TO_TCHAR(PropName);
						if (Name != PropertyAddrToSearchFor)
							continue;

						FAngelscriptTypeUsage PropUsage = FAngelscriptTypeUsage::FromProperty(ScriptType, i);
						if (PropUsage.GetDebuggerValue((void*)((SIZE_T)Object + (SIZE_T)Offset), Value))
						{
							if (PropUsage.EqualsUnqualified(ReturnValue) && PropUsage.bIsReference == ReturnValue.bIsReference)
							{
								OutValue.NonTemporaryAddress = Value.Address;
							}

							if (Value.AddressToMonitor != nullptr)
							{
								OutValue.SetAddressToMonitor(Value.AddressToMonitor, Value.AddressToMonitorValueSize);
							}
							return;
						}
					}

					if (((asCObjectType*)ScriptType)->derivedFrom != nullptr)
						ScriptType = ((asCObjectType*)ScriptType)->derivedFrom;
					else if (((asCObjectType*)ScriptType)->shadowType != nullptr)
						ScriptType = ((asCObjectType*)ScriptType)->shadowType;
					else
						break;
				}

				if (ContainerClass == nullptr)
				{
					return;
				}

				for (TFieldIterator<FProperty> It(ContainerClass); It; ++It)
				{
					FProperty* Property = *It;
					if (Property->GetName() != PropertyAddrToSearchFor)
						continue;

					// Can't bind static arrays. SAD!
					if (Property->ArrayDim != 1)
						continue;

					FAngelscriptTypeUsage PropUsage = FAngelscriptTypeUsage::FromProperty(Property);
					if (!PropUsage.IsValid())
						continue;

					if (PropUsage.GetDebuggerValue(Property->ContainerPtrToValuePtr<void>(Object), Value, Property))
					{
						if (PropUsage.EqualsUnqualified(ReturnValue) && PropUsage.bIsReference == ReturnValue.bIsReference)
						{
							OutValue.NonTemporaryAddress = Value.Address;
						}

						if (Value.AddressToMonitor != nullptr)
						{
							OutValue.SetAddressToMonitor(Value.AddressToMonitor, Value.AddressToMonitorValueSize);
						}
						return;
					}
				}
			};

			OutValue = MoveTemp(TempValue);
			OutValue.bTemporaryValue = true;
			FetchAddressForMonitoring();
		}
		return bHadValue;
	}

	return false;
}

                                                                                              
bool FAngelscriptTypeUsage::GetDebuggerValue(void* Address, FDebuggerValue& Value) const
{
    return Type != nullptr && AngelscriptCoreExtensionPoints::Private::AllowDebugUsage(*this)
        && Type->GetDebuggerValue(*this, Address, Value);
}
bool FAngelscriptTypeUsage::GetDebuggerValue(void* Address, FDebuggerValue& Value, FProperty* NativeProperty) const
{
    return Type != nullptr && AngelscriptCoreExtensionPoints::Private::AllowDebugUsage(*this)
        && (!NativeProperty || AngelscriptCoreExtensionPoints::Private::AllowDebugOwner(NativeProperty->GetOwnerStruct()))
        && Type->GetDebuggerValue(*this, Address, Value, NativeProperty);
}
bool FAngelscriptTypeUsage::GetDebuggerScope(void* Address, FDebuggerScope& Scope) const
{
    return Type != nullptr && AngelscriptCoreExtensionPoints::Private::AllowDebugUsage(*this)
        && Type->GetDebuggerScope(*this, Address, Scope);
}
bool FAngelscriptTypeUsage::GetDebuggerMember(void* Address, const FString& Member, FDebuggerValue& Value) const
{
    return Type != nullptr && AngelscriptCoreExtensionPoints::Private::AllowDebugUsage(*this)
        && Type->GetDebuggerMember(*this, Address, Member, Value);
}
                                                                                            

                                                                                                         
#include "ClassGenerator/AngelscriptPropertyInitialization.h"
FStructProperty* FAngelscriptType::CreateStructPropertyStorage(const FPropertyParams& Params)
{
    return CreateAngelscriptStructProperty(Params.Outer, Params.PropertyName);
}
bool FAngelscriptType::SupportsNativeStructProperty(const FAngelscriptType& Type)
{
    AngelscriptCoreExtensionPoints::Private::FNativeStructPropertyScope Scope(Type);
    return Scope.Adapter != nullptr;
}
UStruct* FAngelscriptType::GetUnrealStruct(const FAngelscriptTypeUsage& Usage) const
{
    AngelscriptCoreExtensionPoints::Private::FNativeStructPropertyScope Scope(*this);
    return Scope.Adapter ? Scope.Adapter->GetUnrealStruct(Usage) : nullptr;
}
bool FAngelscriptType::CanCreateProperty(const FAngelscriptTypeUsage& Usage) const
{
    AngelscriptCoreExtensionPoints::Private::FNativeStructPropertyScope Scope(*this);
    return Scope.Adapter && Scope.Adapter->CanCreateProperty(Usage);
}
FProperty* FAngelscriptType::CreateProperty(const FAngelscriptTypeUsage& Usage, const FPropertyParams& Params) const
{
    AngelscriptCoreExtensionPoints::Private::FNativeStructPropertyScope Scope(*this);
    if (Scope.Adapter) return Scope.Adapter->CreateProperty(Usage, Params);
    ensure(false);
    return nullptr;
}
bool FAngelscriptType::MatchesProperty(const FAngelscriptTypeUsage& Usage, const FProperty* Property, EPropertyMatchType MatchType) const
{
    AngelscriptCoreExtensionPoints::Private::FNativeStructPropertyScope Scope(*this);
    return Scope.Adapter && Scope.Adapter->MatchesProperty(Usage, Property, MatchType);
}
bool FAngelscriptType::CanBeArgument(const FAngelscriptTypeUsage& Usage) const
{
    AngelscriptCoreExtensionPoints::Private::FNativeStructPropertyScope Scope(*this);
    return Scope.Adapter && Scope.Adapter->CanBeArgument(Usage);
}
void FAngelscriptType::SetArgument(const FAngelscriptTypeUsage& Usage, int32 Index, asIScriptContext* Context, FFrame& Stack, const FArgData& Data) const
{
    AngelscriptCoreExtensionPoints::Private::FNativeStructPropertyScope Scope(*this);
    if (Scope.Adapter) Scope.Adapter->SetArgument(Usage, Index, Context, Stack, Data);
    else ensure(false);
}
bool FAngelscriptType::CanBeReturned(const FAngelscriptTypeUsage& Usage) const
{
    AngelscriptCoreExtensionPoints::Private::FNativeStructPropertyScope Scope(*this);
    return Scope.Adapter && Scope.Adapter->CanBeReturned(Usage);
}
void FAngelscriptType::GetReturnValue(const FAngelscriptTypeUsage& Usage, asIScriptContext* Context, void* Destination) const
{
    AngelscriptCoreExtensionPoints::Private::FNativeStructPropertyScope Scope(*this);
    if (Scope.Adapter) Scope.Adapter->GetReturnValue(Usage, Context, Destination);
    else ensure(false);
}
                                                                                                       
