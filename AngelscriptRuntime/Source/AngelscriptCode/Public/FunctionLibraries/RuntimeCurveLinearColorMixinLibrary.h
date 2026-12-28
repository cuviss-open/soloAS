
#pragma once

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "RuntimeCurveLinearColorMixinLibrary.generated.h"

UCLASS(meta = (ScriptMixin = "FRuntimeCurveLinearColor"))
class ANGELSCRIPTCODE_API URuntimeCurveLinearColorMixinLibrary  : public UObject
{
	GENERATED_BODY()
	
public:

	UFUNCTION(ScriptCallable, Category = "Math|Curves")
	static void AddDefaultKey(FRuntimeCurveLinearColor& Target, float InTime, FLinearColor InColor)
	{
		Target.ColorCurves[0].AddKey(InTime, InColor.R);
		Target.ColorCurves[1].AddKey(InTime, InColor.G);
		Target.ColorCurves[2].AddKey(InTime, InColor.B);
		Target.ColorCurves[3].AddKey(InTime, InColor.A);
	}

	UFUNCTION(ScriptCallable, Category = "Math|Curves")
	static FLinearColor GetLinearColorValue(FRuntimeCurveLinearColor& Target, float InTime)
	{
		return Target.GetLinearColorValue(InTime);
	}

	UFUNCTION(ScriptCallable, Category = "Math|Curves")
	static void GetTimeRange(const FRuntimeCurveLinearColor& Target, float& MinTime, float& MaxTime)
	{
		float FirstKeyTime = BIG_NUMBER;
		float LastKeyTime = -BIG_NUMBER;
		for (const auto& Curve : Target.ColorCurves)
		{
			if (Curve.GetNumKeys() <= 0)
				continue;
			
			float CurveStartTime = Curve.GetFirstKey().Time;
			if (CurveStartTime < FirstKeyTime)
				FirstKeyTime = CurveStartTime;
				
			float CurveEndTime = Curve.GetLastKey().Time;
			if (CurveEndTime > LastKeyTime)
				LastKeyTime = CurveEndTime;
		}
		
		MinTime = FirstKeyTime;
		MaxTime = LastKeyTime;
	}

	UFUNCTION(ScriptCallable, Category = "Math|Curves", Meta = (ScriptName = "GetTimeRange"))
	static void GetTimeRange_Double(const FRuntimeCurveLinearColor& Target, double& MinTime, double& MaxTime)
	{
		float MinTimeFlt, MaxTimeFlt;
		GetTimeRange(Target, MinTimeFlt, MaxTimeFlt);
		MinTime = MinTimeFlt;
		MaxTime = MaxTimeFlt;
	}
};
