#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "DreamCameraTypes.h"
#include "DreamCameraNode.generated.h"

/** Configuration is authored inline. Each observer evaluates its own transient copies.
 * Keep evaluation local to this object and Pose. Persistent custom state must be
 * reflected for checkpoint/preview copies, or supplied by the input snapshot.
 */
UCLASS(Abstract, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class DREAMCAMERA_API UDreamCameraNode : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Node")
	bool bEnabled = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Node")
	FName Label;

	UFUNCTION(BlueprintNativeEvent, Category="Dream Camera")
	void Evaluate(const FDreamCameraContext& Context, UPARAM(ref) FDreamCameraPose& Pose);
	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) {}

	UFUNCTION(BlueprintNativeEvent, Category="Dream Camera")
	void ResetState();
	virtual void ResetState_Implementation() {}
};
