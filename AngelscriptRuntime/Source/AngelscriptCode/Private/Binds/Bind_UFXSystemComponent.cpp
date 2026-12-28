#include "AngelscriptBinds.h"
#include "AngelscriptManager.h"
                                                                                                                            
// SOLOAS-COMPAT-BEGIN(<5.9) UE 5.4-5.8 expose UFXSystemComponent via Particles/ParticleSystemComponent.h [test: ASRegression] [id: CS.Compatibility.Runtime.Bind_UFXSystemComponent.LegacyHeaderInclude]
#include "SoloASEngineCompat.h"
#if SOLOAS_UE_BEFORE(5, 9)
#include "Particles/ParticleSystemComponent.h"
#else
#include "FXSystemComponent.h"
#endif
// SOLOAS-COMPAT-END
                                                                                                                          

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_UFXSystemComponent(FAngelscriptBinds::EOrder::Late, [] {
	auto FXSystemComponent = FAngelscriptBinds::ExistingClass("UFXSystemComponent");

	FXSystemComponent.Method("void DeactivateImmediate()", METHODPR_TRIVIAL(void, UFXSystemComponent, DeactivateImmediate, ()));
	});
