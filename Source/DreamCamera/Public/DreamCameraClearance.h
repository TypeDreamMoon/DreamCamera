#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "DreamCameraClearance.generated.h"

/** Distances are in centimetres and times in seconds. */
USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraCollisionSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collision", meta = (ClampMin = "0", Units = "cm"))
	float Radius = 12.f;

	/** Additional clearance along the sweep after accounting for the probe radius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collision", meta = (ClampMin = "0", Units = "cm"))
	float Padding = 1.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prediction")
	bool bPredict = true;

	/** Three independent time offsets. A zero component disables that sample. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prediction", meta = (EditCondition = "bPredict"))
	FVector LookAheadSeconds = FVector(0.06, 0.13, 0.21);

	/** Suppress prediction for small pivot and camera offset velocities (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Prediction", meta = (ClampMin = "0", EditCondition = "bPredict"))
	float PivotSpeedThreshold = 46.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Prediction", meta = (ClampMin = "0", EditCondition = "bPredict"))
	float SwingSpeedThreshold = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Prediction", meta = (ClampMin = "0", EditCondition = "bPredict"))
	float MaxPivotSpeed = 760.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Prediction", meta = (ClampMin = "0", EditCondition = "bPredict"))
	float MaxSwingSpeed = 1240.f;

	/** Time at which distant samples have lost their maximum influence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Prediction", meta = (ClampMin = "0.001", EditCondition = "bPredict"))
	float FalloffSeconds = 0.25f;

	/** Fraction of predicted compression discarded at the end of the falloff. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Prediction", meta = (ClampMin = "0", ClampMax = "1", EditCondition = "bPredict"))
	float MaxFalloff = 0.6f;

	/** Follow authored distance changes immediately when both rays are free.
	 * An arm that is obstructed or recovering still obeys its physical limits. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Response")
	bool bFollowFreeZoom = false;

	/** Speed limit in cm/s for predicted retraction. Actual hits apply immediately. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Response", meta = (ClampMin = "0"))
	float RetractSpeed = 1020.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Response", meta = (ClampMin = "0"))
	float ExtendSpeed = 350.f;

	/** Exponential recovery rate in inverse seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Response", meta = (ClampMin = "0"))
	float RecoveryRate = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Response", meta = (ClampMin = "0"))
	float SettleRate = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Response", meta = (ClampMin = "0", Units = "cm"))
	float SettleDistance = 15.f;

	/** Minimum compression needed to delay recovery. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Response", meta = (ClampMin = "0", Units = "cm"))
	float HoldThreshold = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Response", meta = (ClampMin = "0", Units = "s"))
	float RetractionHold = 0.245f;

	/** Contact hold times for slow and fast lateral motion, respectively. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Response", meta = (ClampMin = "0"))
	FVector2D GapHoldSeconds = FVector2D(0.23, 0.48);

	/** Lateral speed range in cm/s for interpolating GapHoldSeconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Response", meta = (ClampMin = "0"))
	FVector2D LateralSpeedRange = FVector2D(100., 410.);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Reset", meta = (ClampMin = "0", Units = "s"))
	float CutAfterSeconds = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Reset", meta = (ClampMin = "0", Units = "cm"))
	float TeleportDistance = 145.f;
};

struct DREAMCAMERA_API FDreamCameraClearanceResult
{
	FVector Location = FVector::ZeroVector;
	/** Final radial distance, always bounded by Clear. */
	float Distance = 0.f;
	/** Padded clearance measured on the current segment. */
	float Clear = 0.f;
	/** Look-ahead target before applying speed limits and recovery delays. */
	float Limit = 0.f;
	/** Reports a present obstruction, independent of prediction and recovery. */
	bool bBlocked = false;
};

/** Numeric history for handing off an existing spring arm or another camera.
 * DesiredOffset is the unconstrained eye minus the pivot. Distance is the
 * previous safe radial distance. Never use this in place of a live sweep. */
USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraClearanceHistory
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Collision")
	FVector Pivot = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Collision")
	FVector DesiredOffset = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Collision")
	float Distance = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Collision")
	float HoldSeconds = 0.f;
};

/** Keep one value per camera. Copy the complete state to checkpoint or branch playback. */
struct DREAMCAMERA_API FDreamCameraClearanceState
{
	void Reset();
	float GetDistance() const { return Distance; }
	bool HasHistory() const { return bInitialized; }
	bool GetHistory(FDreamCameraClearanceHistory& Out) const;
	bool Seed(const FDreamCameraClearanceHistory& History);

	/**
	 * Sweep receives start, end and radius. Return the travel distance of the probe centre
	 * before padding, zero for initial penetration, or a negative value for a miss.
	 * Velocity is the tracked subject's world velocity, used to bridge short lateral gaps.
	 * Prediction uses measured motion of the pivot and desired offset. No callback is retained.
	 */
	FDreamCameraClearanceResult Solve(const FVector& Origin, const FVector& Desired,
		const FVector& Velocity, float DeltaSeconds, bool bCut,
		const FDreamCameraCollisionSettings& Settings,
		TFunctionRef<float(const FVector&, const FVector&, float)> Sweep);

private:
	FVector PreviousPivot = FVector::ZeroVector;
	FVector PreviousOffset = FVector::ZeroVector;
	float Distance = 0.f;
	float HoldRemaining = 0.f;
	bool bInitialized = false;
};
