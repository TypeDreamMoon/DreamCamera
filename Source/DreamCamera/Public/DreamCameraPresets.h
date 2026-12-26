#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DreamCameraPresets.generated.h"

class UDreamCameraAsset;

UENUM(BlueprintType)
enum class EDreamCameraPreset : uint8
{
	FirstPerson,
	Shoulder,
	TopDown,
	Vehicle,
	OrbitTarget
};

/** Editable runtime examples that require no content assets. */
UCLASS()
class DREAMCAMERA_API UDreamCameraPresets : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Each call creates a distinct temporary asset, rig and set of inline nodes.
	 * Keep a reflected reference to the result until it is assigned to a component.
	 */
	UFUNCTION(BlueprintCallable, Category="Dream Camera", meta=(DefaultToSelf="Outer", DisplayName="Create Camera Preset"))
	static UDreamCameraAsset* CreatePreset(UObject* Outer, EDreamCameraPreset Preset);
};
