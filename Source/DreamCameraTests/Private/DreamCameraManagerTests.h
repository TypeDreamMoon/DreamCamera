#pragma once

#include "DreamPlayerCameraManager.h"
#include "DreamCameraRig.h"
#include "DreamCameraManagerTests.generated.h"

UCLASS(Transient, NotBlueprintable, NotPlaceable)
class ADreamCameraManagerTestSubject : public AActor, public IDreamCameraSubject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<UDreamCameraAsset> Recipe;

	virtual UDreamCameraAsset* DescribeCamera_Implementation(APlayerController*, FDreamCameraContext& Context) override
	{
		Context.ControlRotation = FRotator::ZeroRotator;
		return Recipe.Get();
	}
};
