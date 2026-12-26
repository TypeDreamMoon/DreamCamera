#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "DreamCameraTypes.h"
#include "UObject/Interface.h"
#include "DreamPlayerCameraManager.generated.h"

class UDreamCameraAsset;
class UDreamCameraComponent;

/** Opt-in view target. The provider supplies a template and data, never a shared evaluator. */
UINTERFACE(BlueprintType)
class DREAMCAMERA_API UDreamCameraSubject : public UInterface
{
	GENERATED_BODY()
};

class DREAMCAMERA_API IDreamCameraSubject
{
	GENERATED_BODY()
public:
	/** Return null to keep the target's existing CalcCamera result. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Dream Camera")
	UDreamCameraAsset* DescribeCamera(APlayerController* Viewer, UPARAM(ref) FDreamCameraContext& Context);
};

/** Optional host, one observer per local manager and active view target.
 * Camera actors and subjects without a recipe retain the normal engine path.
 */
UCLASS(Blueprintable)
class DREAMCAMERA_API ADreamPlayerCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category="Dream Camera")
	UDreamCameraComponent* FindObserver(AActor* Subject) const;

protected:
	virtual void DoUpdateCamera(float DeltaTime) override;
	virtual void UpdateViewTargetInternal(FTViewTarget& OutVT,float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void PruneObservers(bool bReleaseAll);

	UPROPERTY(Transient)
	TMap<TWeakObjectPtr<AActor>,TObjectPtr<UDreamCameraComponent>> Observers;
};
