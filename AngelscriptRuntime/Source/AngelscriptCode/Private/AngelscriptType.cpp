
#include "AngelscriptType.h"
                                                                                              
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

FAngelscriptTypeUsage FAngelscriptTypeUsage::DefaultUsage;

void* FAngelscriptType::TAG_UserData_Delegate = (void*)(SIZE_T*)0x1;
void* FAngelscriptType::TAG_UserData_Multicast_Delegate = (void*)(SIZE_T*)0x2;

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
	TArray<TSharedRef<FAngelscriptType>> RegisteredTypes;
	TMap<FString, TSharedRef<FAngelscriptType>> TypesByAngelscriptName;
	TMap<UClass*, TSharedRef<FAngelscriptType>> TypesByClass;
	TMap<void*, TSharedRef<FAngelscriptType>> TypesByData;

	TArray<FAngelscriptType::FTypeFinder> TypeFinders;
	TArray<TSharedRef<FAngelscriptType>> TypesImplementingProperties;

	static FAngelscriptTypeDatabase& Get()
	{
		static FAngelscriptTypeDatabase Database;
		return Database;
	}
};


const TArray<TSharedRef<FAngelscriptType>>& FAngelscriptType::GetTypes()
{
	auto& Database = FAngelscriptTypeDatabase::Get();
	return Database.RegisteredTypes;
}

void FAngelscriptType::Register(TSharedRef<FAngelscriptType> Type)
{
	auto& Database = FAngelscriptTypeDatabase::Get();
	Database.RegisteredTypes.Add(Type);

	FString AngelscriptName = Type->GetAngelscriptTypeName();
	if (!Database.TypesByAngelscriptName.Contains(AngelscriptName))
	{
		Database.TypesByAngelscriptName.Add(AngelscriptName, Type);
	}
	else
	{
		UE_LOG(Angelscript, Error, TEXT("Angelscript type %s already exists!"), *AngelscriptName);
		ensure(false);
		return;
	}

	UClass* Class = Type->GetClass(FAngelscriptTypeUsage::DefaultUsage);
	if (Class != nullptr)
	{
		if (!Database.TypesByClass.Contains(Class))
		{
			Database.TypesByClass.Add(Class, Type);
		}
		else
		{
			UE_LOG(Angelscript, Error, TEXT("Angelscript type %s is bound to UClass %s that already has a binding!"),
				*AngelscriptName, *Class->GetName());
			ensure(false);
		}
	}

	void* Data = Type->GetData();
	if (Data != nullptr)
	{
		if (!Database.TypesByData.Contains(Data))
		{
			Database.TypesByData.Add(Data, Type);
		}
		else
		{
			UE_LOG(Angelscript, Error, TEXT("Angelscript type %s is bound to Data 0x%x that already has a binding!"),
				*AngelscriptName, Data);
			ensure(false);
		}
	}

	if (Type->CanQueryPropertyType())
	{
		Database.TypesImplementingProperties.Add(Type);
	}
}


void FAngelscriptType::RegisterAlias(const FString& Alias, TSharedRef<FAngelscriptType> Type)
{
	auto& Database = FAngelscriptTypeDatabase::Get();
	Database.TypesByAngelscriptName.Add(Alias, Type);
}

                                                                                                   
bool FAngelscriptType::ReindexBlueprintCarrierView(TSharedRef<FAngelscriptType> Type,
    UClass* PreviousClass, UClass* ReplacementClass, FString& Diagnostic, bool& bBusy)
{
    bBusy = false;
    if (!IsInGameThread() || !IsAngelscriptExecutionWriterHeldByCurrentThread())
    { Diagnostic = TEXT("Blueprint view replacement requires the execution writer."); bBusy = true; return false; }
    auto& Index = FAngelscriptTypeDatabase::Get().TypesByClass;
    const auto* Previous = Index.Find(PreviousClass);
    const auto* Replacement = Index.Find(ReplacementClass);
    auto* Info = Type->GetAngelscriptTypeInfo(FAngelscriptTypeUsage::DefaultUsage);
    if (!IsInGameThread() || IsGarbageCollecting() || !PreviousClass || !ReplacementClass
        || !Previous || &Previous->Get() != &Type.Get() || (Replacement && &Replacement->Get() != &Type.Get())
        || Type->GetClass(FAngelscriptTypeUsage::DefaultUsage) != PreviousClass
        || !Info || (Info->GetUserData() != PreviousClass && Info->GetUserData() != ReplacementClass) || Info->GetEngine() != FAngelscriptManager::Get().GetScriptEngine()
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
    if (PreviousClass != ReplacementClass) Index.Remove(PreviousClass);
    Index.Add(ReplacementClass, Type);
    return true;
}
                                                                                                 

void FAngelscriptType::RegisterTypeFinder(FTypeFinder Finder)
{
	auto& Database = FAngelscriptTypeDatabase::Get();
	Database.TypeFinders.Add(Finder);
}

TSharedPtr<FAngelscriptType> FAngelscriptType::GetByAngelscriptTypeName(const FString& Name)
{
	auto* Found = FAngelscriptTypeDatabase::Get().TypesByAngelscriptName.Find(Name);
	if (Found == nullptr)
		return nullptr;
	else
		return *Found;
}

TSharedPtr<FAngelscriptType> FAngelscriptType::GetByClass(UClass* ForClass)
{
	auto* Found = FAngelscriptTypeDatabase::Get().TypesByClass.Find(ForClass);
	if (Found == nullptr)
		return nullptr;
	else
		return *Found;
}

TSharedPtr<FAngelscriptType> FAngelscriptType::GetByData(void* ForData)
{
	auto* Found = FAngelscriptTypeDatabase::Get().TypesByData.Find(ForData);
	if (Found == nullptr)
		return nullptr;
	else
		return *Found;
}

TSharedPtr<FAngelscriptType> FAngelscriptType::GetByProperty(FProperty* Property, bool bQueryTypeFinders)
{
	auto& Database = FAngelscriptTypeDatabase::Get();

	// Query any Type Finders that were registered for a type
	if (bQueryTypeFinders)
	{
		FAngelscriptTypeUsage Usage;
		for (auto& Finder : Database.TypeFinders)
		{
			if (Finder(Property, Usage))
				return Usage.Type;
		}
	}

	// Type finders didn't result in anything, query the list of
	// types that implement properties.
	for (auto& CheckType : Database.TypesImplementingProperties)
	{
		if (CheckType->MatchesProperty(FAngelscriptTypeUsage::DefaultUsage, Property, FAngelscriptType::EPropertyMatchType::TypeFinder))
			return CheckType;
	}

	// No implementing type found
	return nullptr;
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
	if (!Type.IsValid())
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
	if (!Type.IsValid())
		return nullptr;

	UClass* Class = Type->GetClass(*this);
	if (Class != nullptr)
		return Class;

	// Might need to look it up from the scriptclass instead
	if (ScriptClass != nullptr)
	{
		if (ScriptClass->GetFlags() & asOBJ_SCRIPT_OBJECT)
		{
			if (ScriptClass->GetFlags() & asOBJ_REF)
			{
				return (UClass*)ScriptClass->GetUserData();
			}
		}
	}

	return nullptr;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromProperty(FProperty* Property)
{
	FAngelscriptTypeUsage Usage;

	// Query any Type Finders that were registered for a type
	auto& Database = FAngelscriptTypeDatabase::Get();
	for (auto& Finder : Database.TypeFinders)
	{
		if (Finder(Property, Usage))
			break;
	}

	if (!Usage.Type.IsValid())
	{
		Usage.Type = FAngelscriptType::GetByProperty(Property, false);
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
	FAngelscriptTypeUsage Usage;
	Usage.Type = FAngelscriptType::GetByClass(Class);
	if (!Usage.Type.IsValid())
	{
		UASClass* ASClass = Cast<UASClass>(Class);
                                                                                                                                 
		if (ASClass != nullptr && GetAngelscriptClassScriptType(ASClass) != nullptr)
                                                                                                                               
		{
			Usage.Type = FAngelscriptType::GetScriptObject();
                                                                                                                                      
			Usage.ScriptClass = GetAngelscriptClassScriptType(ASClass);
                                                                                                                                    
		}
	}

	return Usage;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromStruct(UScriptStruct* Struct)
{
	FAngelscriptTypeUsage Usage;
	Usage.Type = FAngelscriptType::GetByData(Struct);
	if (!Usage.Type.IsValid())
	{
		UASStruct* ASStruct = Cast<UASStruct>(Struct);
		if (ASStruct != nullptr && ASStruct->ScriptType != nullptr)
		{
			Usage.Type = FAngelscriptType::GetScriptStruct();
			Usage.ScriptClass = (asITypeInfo*)ASStruct->ScriptType;
		}
	}

	return Usage;
}

FAngelscriptTypeUsage FAngelscriptTypeUsage::FromParam(asIScriptFunction* Function, int32 ParamIndex)
{
	int TypeId;
	asDWORD Flags;
	
	// TODO: Default values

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
	case asTYPEID_BOOL: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("bool")); break;
	case asTYPEID_INT8: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("int8")); break;
	case asTYPEID_INT16: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("int16")); break;
	case asTYPEID_INT32: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("int")); break;
	case asTYPEID_INT64: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("int64")); break;
	case asTYPEID_UINT8: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("uint8")); break;
	case asTYPEID_UINT16: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("uint16")); break;
	case asTYPEID_UINT32: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("uint")); break;
	case asTYPEID_UINT64: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("uint64")); break;
	case asTYPEID_FLOAT32: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("float32")); break;
	case asTYPEID_FLOAT64: Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(TEXT("float64")); break;
	}

	// Look up other script types
	if(!Usage.Type.IsValid())
	{
		auto& Manager = FAngelscriptManager::Get();
		asCTypeInfo* ScriptType = (asCTypeInfo*)Manager.Engine->GetTypeInfoById(TypeId);
		if (ScriptType != nullptr)
		{
			// Script objects use a specialized type that isn't in the normal by-name map
			if (ScriptType->flags & asOBJ_SCRIPT_OBJECT)
			{
				if (ScriptType->flags & asOBJ_VALUE)
				{
					void* UserData = (void*)ScriptType->plainUserData;
					if (UserData == FAngelscriptType::TAG_UserData_Delegate)
					{
						Usage.Type = FAngelscriptType::GetScriptDelegate();
					}
					else if (UserData == FAngelscriptType::TAG_UserData_Multicast_Delegate)
					{
						Usage.Type = FAngelscriptType::GetScriptMulticastDelegate();
					}
					else if (UserData == nullptr)
					{
						Usage.Type = FAngelscriptType::GetScriptStruct();
					}
					else
					{
						UObject* UserObj = (UObject*)UserData;
						UDelegateFunction* DelegateSignature = Cast<UDelegateFunction>(UserObj);
						if (DelegateSignature != nullptr)
						{
							if (DelegateSignature->HasAnyFunctionFlags(FUNC_MulticastDelegate))
								Usage.Type = FAngelscriptType::GetScriptMulticastDelegate();
							else
								Usage.Type = FAngelscriptType::GetScriptDelegate();
						}
						else
						{
							Usage.Type = FAngelscriptType::GetScriptStruct();
						}
					}
				}
				else
					Usage.Type = FAngelscriptType::GetScriptObject();

				Usage.ScriptClass = ScriptType;
				return Usage;
			}

			if (ScriptType->flags & asOBJ_ENUM)
			{
				if (ScriptType->module != nullptr)
				{
					// This is a script enum, so we should use our generic script enum type
					Usage.Type = FAngelscriptType::GetScriptEnum();
					Usage.ScriptClass = ScriptType;
					return Usage;
				}
			}

			Usage.Type = FAngelscriptType::GetByAngelscriptTypeName(ANSI_TO_TCHAR(ScriptType->GetName()));
			Usage.ScriptClass = ScriptType;

			// Add type usage for template subtypes
			if (ScriptType->flags & asOBJ_VALUE)
			{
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
		&& (ScriptClass == Other.ScriptClass || !Type.IsValid() || Type->IsTypeEquivalent(*this, Other));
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
		&& (ScriptClass == Other.ScriptClass || !Type.IsValid() || Type->IsTypeEquivalent(*this, Other));
}

FString FAngelscriptTypeUsage::GetFriendlyTypeName() const
{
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

TSharedPtr<FAngelscriptType>& FAngelscriptType::GetScriptObject()
{
	static TSharedPtr<FAngelscriptType> ScriptObjectType;
	return ScriptObjectType;
}

void FAngelscriptType::SetScriptObject(TSharedPtr<FAngelscriptType> Type)
{
	GetScriptObject() = Type;
}

TSharedPtr<FAngelscriptType>& FAngelscriptType::GetScriptStruct()
{
	static TSharedPtr<FAngelscriptType> ScriptStructType;
	return ScriptStructType;
}

void FAngelscriptType::SetScriptStruct(TSharedPtr<FAngelscriptType> Type)
{
	GetScriptStruct() = Type;
}

TSharedPtr<FAngelscriptType>& FAngelscriptType::GetScriptDelegate()
{
	static TSharedPtr<FAngelscriptType> ScriptDelegateType;
	return ScriptDelegateType;
}

void FAngelscriptType::SetScriptDelegate(TSharedPtr<FAngelscriptType> Type)
{
	GetScriptDelegate() = Type;
}

TSharedPtr<FAngelscriptType>& FAngelscriptType::GetScriptMulticastDelegate()
{
	static TSharedPtr<FAngelscriptType> ScriptMulticastDelegateType;
	return ScriptMulticastDelegateType;
}

void FAngelscriptType::SetScriptMulticastDelegate(TSharedPtr<FAngelscriptType> Type)
{
	GetScriptMulticastDelegate() = Type;
}

TSharedPtr<FAngelscriptType>& FAngelscriptType::GetScriptEnum()
{
	static TSharedPtr<FAngelscriptType> ScriptEnumType;
	return ScriptEnumType;
}

void FAngelscriptType::SetScriptEnum(TSharedPtr<FAngelscriptType> Type)
{
	GetScriptEnum() = Type;
}

TSharedPtr<FAngelscriptType>& FAngelscriptType::ScriptFloatType()
{
	static TSharedPtr<FAngelscriptType> Type;
	return Type;
}

TSharedPtr<FAngelscriptType>& FAngelscriptType::ScriptDoubleType()
{
	static TSharedPtr<FAngelscriptType> Type;
	return Type;
}

TSharedPtr<FAngelscriptType>& FAngelscriptType::ScriptFloatParamExtendedToDoubleType()
{
	static TSharedPtr<FAngelscriptType> Type;
	return Type;
}

TSharedPtr<FAngelscriptType>& FAngelscriptType::ScriptBoolType()
{
	static TSharedPtr<FAngelscriptType> Type;
	return Type;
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
			if (ScriptFunction->hiddenArgumentIndex != 0 || ScriptFunction->hiddenArgumentDefault != "__WorldContext")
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
    return Type.IsValid() && AngelscriptCoreExtensionPoints::Private::AllowDebugUsage(*this)
        && Type->GetDebuggerValue(*this, Address, Value);
}
bool FAngelscriptTypeUsage::GetDebuggerValue(void* Address, FDebuggerValue& Value, FProperty* NativeProperty) const
{
    return Type.IsValid() && AngelscriptCoreExtensionPoints::Private::AllowDebugUsage(*this)
        && (!NativeProperty || AngelscriptCoreExtensionPoints::Private::AllowDebugOwner(NativeProperty->GetOwnerStruct()))
        && Type->GetDebuggerValue(*this, Address, Value, NativeProperty);
}
bool FAngelscriptTypeUsage::GetDebuggerScope(void* Address, FDebuggerScope& Scope) const
{
    return Type.IsValid() && AngelscriptCoreExtensionPoints::Private::AllowDebugUsage(*this)
        && Type->GetDebuggerScope(*this, Address, Scope);
}
bool FAngelscriptTypeUsage::GetDebuggerMember(void* Address, const FString& Member, FDebuggerValue& Value) const
{
    return Type.IsValid() && AngelscriptCoreExtensionPoints::Private::AllowDebugUsage(*this)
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
                                                                                                       
