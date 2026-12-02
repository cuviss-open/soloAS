// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
                                                                
                                                                          
                                                                
                                           
  
                          
                                                                               
                                                                               
                                                                                 

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "GameplayEffectTypes.h"

#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind ForceBoundUScriptStruct_FGameplayTagBlueprintPropertyMapping((int32)FAngelscriptBinds::EOrder::Early - 1, []
{
	// Equivalent of the origin legacy registration macro(FGameplayTagBlueprintPropertyMapping).
	if (UScriptStruct* Struct = FGameplayTagBlueprintPropertyMapping::StaticStruct())
	{
		Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT(""));
	}
});
#endif

namespace FGameplayTagBlueprintPropertyMapping_CreateByName
{
	FGameplayTagBlueprintPropertyMapping Func(const UClass* InOwnerClass, const FGameplayTag& InTag, const FName& InPropertyName)
	{
		if (!InOwnerClass)
		{
			UE_LOG(LogTemp, Verbose, TEXT("OwnerClass is nullptr"));
			return FGameplayTagBlueprintPropertyMapping();
		}

		FProperty* Property = InOwnerClass->FindPropertyByName(InPropertyName);
		if (!Property)
		{
			UE_LOG(LogTemp, Verbose, TEXT("Failed to find property '%s' in class '%s'."), *InPropertyName.ToString(), *InOwnerClass->GetName());
			return FGameplayTagBlueprintPropertyMapping();
		}

		FGameplayTagBlueprintPropertyMapping NewMapping;
		NewMapping.TagToMap = InTag;
		NewMapping.PropertyToEdit = TFieldPath<FProperty>(Property);
		NewMapping.PropertyName = InPropertyName;
		NewMapping.PropertyGuid = FGuid::NewGuid();

		return NewMapping;
	};
}

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGameplayTagBlueprintPropertyMapping((int32)FAngelscriptBinds::EOrder::Late + 100, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGameplayTagBlueprintPropertyMapping");

	ThisBind.Constructor("void f(const UClass OwnerClass, const FGameplayTag& Tag, const FName& PropertyName)", [](FGameplayTagBlueprintPropertyMapping* Address, const UClass* OwnerClass, const FGameplayTag& Tag, const FName& PropertyName)
	{
		const auto Temp = FGameplayTagBlueprintPropertyMapping_CreateByName::Func(OwnerClass, Tag, PropertyName);
		new(Address) FGameplayTagBlueprintPropertyMapping(Temp);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FGameplayTagBlueprintPropertyMapping");

	ThisBind.Constructor("void f(const UObject OwnerObject, const FGameplayTag& Tag, const FName& PropertyName)", [](FGameplayTagBlueprintPropertyMapping* Address, const UObject* OwnerObject, const FGameplayTag& Tag, const FName& PropertyName)
	{
		UClass* TempClass = OwnerObject ? OwnerObject->GetClass() : nullptr;
		const FGameplayTagBlueprintPropertyMapping Temp = FGameplayTagBlueprintPropertyMapping_CreateByName::Func(TempClass, Tag, PropertyName);
		new(Address) FGameplayTagBlueprintPropertyMapping(Temp);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FGameplayTagBlueprintPropertyMapping");

	// ThisBind.Property("FGameplayTag TagToMap", &FGameplayTagBlueprintPropertyMapping::TagToMap);
	ThisBind.Property("FName PropertyName", &FGameplayTagBlueprintPropertyMapping::PropertyName);
	ThisBind.Property("FGuid PropertyGuid", &FGameplayTagBlueprintPropertyMapping::PropertyGuid);

});
