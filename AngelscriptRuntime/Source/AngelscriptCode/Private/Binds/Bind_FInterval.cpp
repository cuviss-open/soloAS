#include "AngelscriptBinds.h"
#include "Math/Interval.h"

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FInterval(FAngelscriptBinds::EOrder::Normal, []
{
	auto FFloatInterval_ = FAngelscriptBinds::ExistingClass("FFloatInterval");

	FFloatInterval_.Constructor("void f(float32 InMin, float32 InMax)",
	[](FFloatInterval* Address, float InMin, float InMax)
	{
		new(Address) FFloatInterval(InMin, InMax);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(FFloatInterval_, "FFloatInterval");

	FFloatInterval_.Method("bool Contains(float32 Element) const", [](const FFloatInterval& Interval, float Element) -> bool
	{
		return Interval.Contains(Element);
	});

	FFloatInterval_.Method("float32 Interpolate(float32 Alpha) const", [](const FFloatInterval& Interval, float Alpha) -> float
	{
		return Interval.Interpolate(Alpha);
	});

	auto FInt32Interval_ = FAngelscriptBinds::ExistingClass("FInt32Interval");

	FInt32Interval_.Constructor("void f(int32 InMin, int32 InMax)",
	[](FInt32Interval* Address, int32 InMin, int32 InMax)
	{
		new(Address) FInt32Interval(InMin, InMax);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(FInt32Interval_, "FInt32Interval");
});
