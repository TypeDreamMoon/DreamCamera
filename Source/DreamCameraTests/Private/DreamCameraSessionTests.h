#pragma once

#include "DreamCameraRig.h"
#include "DreamCameraSessionTests.generated.h"

/** Attempts every pose field so the tests can observe the evaluator's write mask. */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class UDreamCameraSessionProbe : public UDreamCameraExecutor
{
	GENERATED_BODY()

public:
	virtual void Evaluate_Implementation(const FDreamCameraContext&, FDreamCameraPose& Pose) override
	{
		Pose.Location.X += 40.;
		Pose.Pivot.Y += 60.;
		Pose.Rotation.Yaw += 90.;
		Pose.FieldOfView += 20.f;
		Pose.FocusDistance += 80.f;
	}
};
