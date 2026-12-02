// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B9d animation direction alias (ledger 132).
// SoloAnimation is the current native-library namespace. The original implementation
// exposed legacy helper::CalculateDirection; old script sources must migrate.
// Stock UKismetAnimationLibrary covers the math. The unused origin include
// and AnimGraphRuntime dependency remain excluded.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "SoloAnimationLibrary.generated.h"

UCLASS()
class ANGELSCRIPTMANUALBINDCORE_API USoloAnimationLibrary: public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	UFUNCTION(ScriptCallable)
	static float CalculateDirection(const FVector& Velocity, const FRotator& BaseRotation)
	{
		if (!Velocity.IsNearlyZero())
		{
			const FMatrix RotMatrix = FRotationMatrix(BaseRotation);
			const FVector ForwardVector = RotMatrix.GetScaledAxis(EAxis::X);
			const FVector RightVector = RotMatrix.GetScaledAxis(EAxis::Y);
			const FVector NormalizedVel = Velocity.GetSafeNormal2D();

			// get a cos(alpha) of forward vector vs velocity
			const float ForwardCosAngle = static_cast<float>(FVector::DotProduct(ForwardVector, NormalizedVel));
			// now get the alpha and convert to degree
			float ForwardDeltaDegree = FMath::RadiansToDegrees(FMath::Acos(ForwardCosAngle));

			// depending on where right vector is, flip it
			const float RightCosAngle = static_cast<float>(FVector::DotProduct(RightVector, NormalizedVel));
			if (RightCosAngle < 0.f)
			{
				ForwardDeltaDegree *= -1.f;
			}

			return ForwardDeltaDegree;
		}

		return 0.f;
	}

};
