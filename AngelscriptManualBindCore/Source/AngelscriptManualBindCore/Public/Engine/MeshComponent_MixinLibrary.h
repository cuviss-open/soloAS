// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Origin declared the first five entries as UFUNCTION(BlueprintCallable); normalized to
// ScriptCallable so the ScriptMixin is exposed to Angelscript (AS-visible names unchanged).
// GetFirstTextureParameterValueOnMaterials keeps the origin UTexture*& out parameter:
// the ScriptMixin path binds it directly and does not go through Bridge signature
// rejection (plan section 5.5).
// Origin relied on PCH for UMaterialInstanceDynamic/UTexture; explicit includes added.
#pragma once

#include "CoreMinimal.h"
#include "Components/MeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture.h"

#include "MeshComponent_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "UMeshComponent"))
class ANGELSCRIPTMANUALBINDCORE_API UMeshComponent_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	// The function is added by c++ mixin.
	UFUNCTION(ScriptCallable, Category = "Material")
	static void SetTextureParameterValueOnMaterials(UMeshComponent* Target, const FName& ParameterName, UTexture* ParameterValue)
	{
		if (!Target || !ParameterValue || ParameterName.IsNone())
		{
			return;
		}

		const TArray<UMaterialInterface*> MaterialInterfaces = Target->GetMaterials();
		for (int32 MaterialIndex = 0; MaterialIndex < MaterialInterfaces.Num(); ++MaterialIndex)
		{
			UMaterialInterface* MaterialInterface = MaterialInterfaces[MaterialIndex];
			if (MaterialInterface)
			{
				UMaterialInstanceDynamic* DynamicMaterial = Cast<UMaterialInstanceDynamic>(MaterialInterface);
				if (!DynamicMaterial)
				{
					DynamicMaterial = Target->CreateAndSetMaterialInstanceDynamic(MaterialIndex);
				}
				DynamicMaterial->SetTextureParameterValue(ParameterName, ParameterValue);
			}
		}

		// To make it simple
		// We don't cache like SetScalarParameterValueOnMaterials or SetVectorParameterValueOnMaterials here
	}

	// The function is added by c++ mixin.
	UFUNCTION(ScriptCallable, Category = "Material")
	static bool GetFirstTextureParameterValueOnMaterials(UMeshComponent* Target, const FName& ParameterName, UTexture*& ParameterValue)
	{
		const TArray<UMaterialInterface*> MaterialInterfaces = Target->GetMaterials();

		for (int32 MaterialIndex = 0; MaterialIndex < MaterialInterfaces.Num(); ++MaterialIndex)
		{
			if (UMaterialInterface* MaterialInterface = MaterialInterfaces[MaterialIndex])
			{
				UMaterialInstanceDynamic* DynamicMaterial = Cast<UMaterialInstanceDynamic>(MaterialInterface);
				if (!DynamicMaterial)
				{
					DynamicMaterial = Target->CreateAndSetMaterialInstanceDynamic(MaterialIndex);
				}

				UTexture* Value = nullptr;
				if (DynamicMaterial->GetTextureParameterValue(ParameterName, Value) && Value)
				{
					ParameterValue = Value;
					return true;
				}
			}
		}

		UE_LOG(LogTemp, Warning,
			TEXT("Texture Parameter %s not found in any material on %s"),
			*ParameterName.ToString(), *Target->GetPathName());

		return false;
	}

	UFUNCTION(ScriptCallable, Category = "Material")
	static bool GetFirstScalarParameterValueFromMaterials(UMeshComponent* Target, const FName ParameterName, float& ParameterValue)
	{
		const TArray<UMaterialInterface*> MaterialInterfaces = Target->GetMaterials();

		for (int32 MaterialIndex = 0; MaterialIndex < MaterialInterfaces.Num(); ++MaterialIndex)
		{
			if (UMaterialInterface* MaterialInterface = MaterialInterfaces[MaterialIndex])
			{
				UMaterialInstanceDynamic* DynamicMaterial = Cast<UMaterialInstanceDynamic>(MaterialInterface);
				if (!DynamicMaterial)
				{
					DynamicMaterial = Target->CreateAndSetMaterialInstanceDynamic(MaterialIndex);
				}

				float Value;
				if (DynamicMaterial->GetScalarParameterValue(ParameterName, Value))
				{
					ParameterValue = Value;
					return true;
				}
			}
		}

		UE_LOG(LogTemp, Warning,
			TEXT("Scalar Parameter %s not found in any material on %s"),
			*ParameterName.ToString(), *Target->GetPathName());

		return false;
	}

	UFUNCTION(ScriptCallable, Category = "Material")
	static bool GetFirstColorParameterValueFromMaterials(UMeshComponent* Target, const FName ParameterName, FLinearColor& ParameterValue)
	{
		const TArray<UMaterialInterface*> MaterialInterfaces = Target->GetMaterials();

		for (int32 MaterialIndex = 0; MaterialIndex < MaterialInterfaces.Num(); ++MaterialIndex)
		{
			if (UMaterialInterface* MaterialInterface = MaterialInterfaces[MaterialIndex])
			{
				UMaterialInstanceDynamic* DynamicMaterial = Cast<UMaterialInstanceDynamic>(MaterialInterface);
				if (!DynamicMaterial)
				{
					DynamicMaterial = Target->CreateAndSetMaterialInstanceDynamic(MaterialIndex);
				}

				FLinearColor Value;
				if (DynamicMaterial->GetVectorParameterValue(ParameterName, Value))
				{
					ParameterValue = Value;
					return true;
				}
			}
		}

		UE_LOG(LogTemp, Warning,
			TEXT("Scalar Parameter %s not found in any material on %s"),
			*ParameterName.ToString(), *Target->GetPathName());

		return false;
	}

	UFUNCTION(ScriptCallable, Category = "Material")
	static bool GetFirstVectorParameterValueFromMaterials(UMeshComponent* Target, const FName ParameterName, FVector& ParameterValue)
	{
		FLinearColor OutValue;
		if (!GetFirstColorParameterValueFromMaterials(Target, ParameterName, OutValue))
		{
			return false;
		}

		ParameterValue.X = OutValue.R;
		ParameterValue.Y = OutValue.G;
		ParameterValue.Z = OutValue.B;
		return true;
	}

	UFUNCTION(ScriptCallable, Category = "Material")
	static UTexture* GetFirstTextureParameterValueOnMaterialsObject(UMeshComponent* Target, const FName& ParameterName)
	{
		UTexture* ParameterValue = nullptr;
		return GetFirstTextureParameterValueOnMaterials(Target, ParameterName, ParameterValue) ? ParameterValue : nullptr;
	}
};
