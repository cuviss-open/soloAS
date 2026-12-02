// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// FAIStimulus, FAIDamageEvent and FAINoiseEvent are USTRUCT(BlueprintType)
// value types that auto-register their shell and UPROPERTYs through
// reflection; this adds the origin's method and constructor binds
// (Late+100), including the origin free-function GetSenseTypeName hung on
// FAIStimulus as a method.
//
// keep-with-fix: the origin FAIDamageEvent constructor decl defaulted
// InHitLocation to FAISystem::InvalidLocation. soloas binds no FAISystem
// namespace (full-tree grep, Product/: zero hits), so that default-value
// expression cannot compile in AS. The constructor is split into two
// overloads that preserve every origin call shape: a 6-arg overload keeping
// the NAME_None tag default in the decl string (a proven default form in
// this product), and a 4-arg overload that forwards
// FAISystem::InvalidLocation/NAME_None in C++ (semantic equivalent of the
// origin default; FAISystem::InvalidLocation is FVector(FLT_MAX) per
// AITypes.h:30). The origin 5-arg shape (explicit hit location, default
// tag) is covered by the 6-arg overload's tag default.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "Perception/AIPerceptionTypes.h"
#include "Perception/AISense_Damage.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "AITypes.h"

static FName GetSenseTypeName(const FAIStimulus& Stimulus)
{
	static const FAISenseID SightID = UAISense::GetSenseID(UAISense_Sight::StaticClass());
	static const FAISenseID HearingID = UAISense::GetSenseID(UAISense_Hearing::StaticClass());
	static const FAISenseID DamageID = UAISense::GetSenseID(UAISense_Damage::StaticClass());

	FString SenseName;
	if (Stimulus.Type == SightID)
		SenseName = TEXT("Sight");
	else if (Stimulus.Type == HearingID)
		SenseName = TEXT("Hearing");
	else if (Stimulus.Type == DamageID)
		SenseName = TEXT("Damage");
	else {
		SenseName = TEXT("Unknown");
	}

	return  FName(SenseName);
}

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FAIStimulus((int32)FAngelscriptBinds::EOrder::Late + 100,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FAIStimulus");

	ThisBind.Method("float32 CalculateAge() const", METHOD_TRIVIAL(FAIStimulus, GetAge));
	ThisBind.Method("bool AgeStimulus(float32 ConstPerceptionAgingRate) ", METHODPR_TRIVIAL(bool, FAIStimulus, AgeStimulus,(float ConstPerceptionAgingRate)));

	ThisBind.Method("bool WasSuccessfullySensed() const", METHOD_TRIVIAL(FAIStimulus, WasSuccessfullySensed));
	ThisBind.Method("bool IsExpired() const", METHOD_TRIVIAL(FAIStimulus, IsExpired));
	ThisBind.Method("void MarkNoLongerSensed()", METHOD_TRIVIAL(FAIStimulus, MarkNoLongerSensed));
	ThisBind.Method("void MarkExpired()", METHOD_TRIVIAL(FAIStimulus, MarkExpired));
	ThisBind.Method("bool IsActive() const", METHOD_TRIVIAL(FAIStimulus, IsActive));
	ThisBind.Method("bool WantsToNotifyOnlyOnPerceptionChange() const", METHOD_TRIVIAL(FAIStimulus, WantsToNotifyOnlyOnPerceptionChange));
	ThisBind.Method("bool IsValid() const", METHOD_TRIVIAL(FAIStimulus, IsValid));

	ThisBind.Method("FName GetSenseTypeName() const",  &GetSenseTypeName);
	SCRIPT_BIND_DOCUMENTATION("Sight|Hearing|Damage|Unknown")

});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FAIDamageEvent((int32)FAngelscriptBinds::EOrder::Late + 100,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FAIDamageEvent");

	ThisBind.Constructor("void f(AActor InDamagedActor, AActor InInstigator, float32 DamageAmount, const FVector& EventLocation, const FVector& InHitLocation, FName InTag = NAME_None)", [](FAIDamageEvent* Address, AActor* InDamagedActor, AActor* InInstigator, float DamageAmount, const FVector& EventLocation, const FVector& InHitLocation, FName InTag)
	{
		new(Address) FAIDamageEvent(InDamagedActor, InInstigator, DamageAmount, EventLocation, InHitLocation, InTag);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FAIDamageEvent");

	// keep-with-fix overload: replaces the origin decl default
	// FAISystem::InvalidLocation (no FAISystem namespace is bound in soloas).
	ThisBind.Constructor("void f(AActor InDamagedActor, AActor InInstigator, float32 DamageAmount, const FVector& EventLocation)", [](FAIDamageEvent* Address, AActor* InDamagedActor, AActor* InInstigator, float DamageAmount, const FVector& EventLocation)
	{
		new(Address) FAIDamageEvent(InDamagedActor, InInstigator, DamageAmount, EventLocation, FAISystem::InvalidLocation, NAME_None);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FAIDamageEvent");
	SCRIPT_BIND_DOCUMENTATION("Compile() has called by it")

	ThisBind.Method("bool IsValid() const", METHOD_TRIVIAL(FAIDamageEvent, IsValid));
	ThisBind.Method("void Compile()", METHOD_TRIVIAL(FAIDamageEvent, Compile));
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FAINoiseEvent((int32)FAngelscriptBinds::EOrder::Late + 100,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FAINoiseEvent");

	ThisBind.Constructor("void f(AActor InInstigator, const FVector& InNoiseLocation, float32 InLoudness = 1.f, float32 InMaxRange = 0.f, FName Tag = NAME_None)", [](FAINoiseEvent* Address, AActor* InInstigator, const FVector& InNoiseLocation, float InLoudness, float InMaxRange, FName Tag)
	{
		new(Address) FAINoiseEvent(InInstigator, InNoiseLocation, InLoudness, InMaxRange, Tag);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FAINoiseEvent");
	SCRIPT_BIND_DOCUMENTATION("Compile() has called by it")

	ThisBind.Method("void Compile()", METHOD_TRIVIAL(FAINoiseEvent, Compile));
});
