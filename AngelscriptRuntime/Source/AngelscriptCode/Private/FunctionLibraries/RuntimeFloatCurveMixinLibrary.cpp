#include "FunctionLibraries/RuntimeFloatCurveMixinLibrary.h"
#include "AngelscriptBinds.h"
#include "AngelscriptCodeModule.h"
#include "Curves/CurveFloat.h"

static void OnPostCurveCreated(UObject* Object, const FString& AssetName)
{
	// When a curve literal asset has been created, make sure the tangents of all the curve points
	// set to Auto mode are updated
	auto* CurveFloat = Cast<UCurveFloat>(Object);
	if (CurveFloat != nullptr)
	{
		CurveFloat->FloatCurve.AutoSetTangents();
	}
}

FAngelscriptBinds::FBind Bind_FloatCurves(FAngelscriptBinds::EOrder::Normal, []
{
	FAngelscriptCodeModule::GetPostLiteralAssetSetup().AddStatic(&OnPostCurveCreated);
});
