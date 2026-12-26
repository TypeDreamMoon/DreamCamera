#include "DreamCameraTypes.h"

bool FDreamCameraContext::IsValid() const
{
	if (Frame<0 || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds<0.f ||
		!FMath::IsFinite(InputIdleSeconds) || !FMath::IsFinite(AspectRatio) || AspectRatio<=0.f ||
		Origin.ContainsNaN() || Facing.ContainsNaN() || Up.ContainsNaN() || Up.IsNearlyZero() ||
		Velocity.ContainsNaN() || Acceleration.ContainsNaN() || ControlRotation.ContainsNaN() ||
		AimRotation.ContainsNaN() || Intent.ContainsNaN() || (bHasTarget && Target.ContainsNaN())) return false;
	for (const auto& Pair : Scalars) if (!FMath::IsFinite(Pair.Value)) return false;
	for (const auto& Pair : Vectors) if (Pair.Value.ContainsNaN()) return false;
	return true;
}
