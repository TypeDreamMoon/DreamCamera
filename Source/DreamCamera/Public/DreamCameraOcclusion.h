#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "DreamCameraOcclusion.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMeshComponent;
class UWorld;

USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraOcclusionSettings
{
	GENERATED_BODY()

	/** Scalar on the supplied fade material. One means fully visible. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	FName CoverageParameter = TEXT("CameraCoverage");

	/** Read the first available vector parameter in this list from each source material. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	TArray<FName> ColorSources;

	/** Destination vector parameter. Leave empty to preserve the fade material's own tint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	FName ColorParameter;

	/** Copy these scalar values by name when the slot is first acquired. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	TArray<FName> ScalarParameters;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fade", meta=(ClampMin="0", ClampMax="1"))
	float MinCoverage = 0.025f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fade", meta=(ClampMin="0", Units="s"))
	float HoldSeconds = 0.085f;

	/** Coverage units per second while occluding. Zero means instantaneous. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fade", meta=(ClampMin="0"))
	float FadeOutRate = 12.f;

	/** Coverage units per second when returning to full visibility. Zero means instantaneous. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fade", meta=(ClampMin="0"))
	float FadeInRate = 4.8f;
};

/** Copyable per-slot history for playing back recorded visibility samples without a world. */
struct DREAMCAMERA_API FDreamCameraOcclusionState
{
	float Step(bool bOccluding, float DeltaSeconds, const FDreamCameraOcclusionSettings& Settings);
	float GetCoverage() const { return Coverage; }
	void Reset() { *this = FDreamCameraOcclusionState{}; }

private:
	float Coverage = 1.f;
	float Remaining = 0.f;
};

/** Runtime bookkeeping. A null instance marks a slot superseded by another material owner. */
USTRUCT()
struct FDreamCameraOcclusionSlot
{
	GENERATED_BODY()

	TWeakObjectPtr<UMeshComponent> Mesh;
	int32 Index = INDEX_NONE;
	FDreamCameraOcclusionState State;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> SavedOverride = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Instance = nullptr;
};

/**
 * Opt-in material replacement for one local observer. The caller selects the components.
 * Keep a reflected reference to this object and call Restore before detaching the observer.
 */
UCLASS(BlueprintType, Transient)
class DREAMCAMERA_API UDreamCameraOcclusion : public UObject
{
	GENERATED_BODY()

public:
	/** Submit the complete selection each frame. An empty selection starts recovery. */
	void Update(UWorld* World, const TArray<UMeshComponent*>& Targets, UMaterialInterface* FadeMaterial,
		float DeltaSeconds, const FDreamCameraOcclusionSettings& Settings);

	UFUNCTION(BlueprintCallable, Category="Dream Camera|Occlusion", meta=(WorldContext="WorldContextObject", DisplayName="Update Occlusion"))
	void UpdateForContext(const UObject* WorldContextObject, const TArray<UMeshComponent*>& Targets,
		UMaterialInterface* FadeMaterial, float DeltaSeconds, const FDreamCameraOcclusionSettings& Settings);

	/** Immediately release all overrides still owned by this observer. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera|Occlusion")
	void Restore();

	/** Lowest coverage among active material slots, or one if none are affected. */
	UFUNCTION(BlueprintPure, Category="Dream Camera|Occlusion")
	float GetCoverage() const { return Coverage; }

	UFUNCTION(BlueprintPure, Category="Dream Camera|Occlusion")
	int32 GetAffectedSlotCount() const { return Affected; }

private:
	UPROPERTY(Transient)
	TArray<FDreamCameraOcclusionSlot> Slots;

	TWeakObjectPtr<UWorld> ActiveWorld;
	TWeakObjectPtr<UMaterialInterface> ActiveMaterial;
	FName ActiveParameter;
	float Coverage = 1.f;
	int32 Affected = 0;
};
