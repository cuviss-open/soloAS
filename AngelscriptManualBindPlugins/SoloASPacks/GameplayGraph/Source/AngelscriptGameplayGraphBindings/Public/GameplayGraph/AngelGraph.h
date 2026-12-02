// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Migrated from BindUnrealToAngelscript: Binds/GameplayGraph/AngelGraph.h
#pragma once
#include "Graph/Graph.h"

#include "AngelGraph.generated.h"

#define UE_API ANGELSCRIPTGAMEPLAYGRAPHBINDINGS_API

UCLASS(Blueprintable)
class UE_API UAngelGraph : public UGraph
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AngelGraph")
	TSubclassOf<UGraphVertex> VertexClass = UGraphVertex::StaticClass();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AngelGraph")
	TSubclassOf<UGraphIsland> IslandClass = UGraphIsland::StaticClass();

private:
	/** Factory functions for creating an appropriately typed node/edge/island. */
	virtual TObjectPtr<UGraphVertex> CreateTypedVertex() const override
	{
		if (VertexClass)
			return NewObject<UGraphVertex>(const_cast<UAngelGraph*>(this), VertexClass);
		return nullptr;
	};
	virtual TObjectPtr<UGraphIsland> CreateTypedIsland() const override
	{
		if (IslandClass)
			return NewObject<UGraphIsland>(const_cast<UAngelGraph*>(this), IslandClass);
		return nullptr;
	};
};

UCLASS(Blueprintable)
class UE_API UAngelGraphVertex: public UGraphVertex
{
	GENERATED_BODY()
public:
	
};

UCLASS(Blueprintable)
class UE_API UAngelGraphIsland : public UGraphIsland
{
	GENERATED_BODY()
public:
	
};

#undef UE_API
