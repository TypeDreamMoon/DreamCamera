#pragma once

#include "CoreMinimal.h"
#include "DreamCameraTypes.h"
#include "DreamCameraBlend.generated.h"

class UCurveFloat;

UENUM(BlueprintType)
enum class EDreamCameraBlend : uint8
{
	Linear,
	Smooth,
	CubicBezier,
	Curve,
	Spring,
	Inertial,
	Orbit
};

USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraTransition
{
	GENERATED_BODY()

	/** Seconds. Zero cuts directly to the next target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blend", meta = (ClampMin = "0", Units = "s"))
	float Duration = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blend")
	EDreamCameraBlend Mode = EDreamCameraBlend::Smooth;

	/** Preserve the outgoing camera's world-space motion across a change of shot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blend")
	bool bPreserveVelocity = true;

	/** Orbit in the lens frame to preserve the pivot's bearing and keep a level
	 * horizon between level shots. Useful for shoulder to overhead changes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blend", meta = (EditCondition = "Mode == EDreamCameraBlend::Orbit"))
	bool bFramePivot = false;

	/** Normalized (time, weight). The other endpoints are (0,0) and (1,1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blend", meta = (EditCondition = "Mode == EDreamCameraBlend::CubicBezier"))
	FVector2D ControlPoint1 = FVector2D(0.25, 0.1);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blend", meta = (EditCondition = "Mode == EDreamCameraBlend::CubicBezier"))
	FVector2D ControlPoint2 = FVector2D(0.25, 1.0);

	/** Sampled over [0,1] at Start. Missing or flat endpoints fall back to smooth interpolation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blend", meta = (EditCondition = "Mode == EDreamCameraBlend::Curve"))
	TObjectPtr<UCurveFloat> Curve = nullptr;

	/** Dimensionless critical damping rate over the duration. Larger values settle earlier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blend", meta = (ClampMin = "1", ClampMax = "32", EditCondition = "Mode == EDreamCameraBlend::Spring"))
	float SpringResponse = 7.0f;
};

/** Copyable, numeric playback state. Each instance drives one continuous camera output. */
struct DREAMCAMERA_API FDreamCameraBlendState
{
	/** Establish a starting view and discard any motion history, e.g. after a teleport. */
	void Reset(const FDreamCameraPose& Pose);

	/** Begin at the last output. Call on the game thread when sampling a curve asset. */
	void Start(const FDreamCameraTransition& Settings);

	/** Evaluate against the live target. Keep ticking outside transitions to track outgoing motion. */
	FDreamCameraPose Step(const FDreamCameraPose& Target, float DeltaSeconds);

	bool IsActive() const { return Elapsed < Duration; }
	float GetAlpha() const { return Alpha; }

private:
	struct FMotion
	{
		FVector Linear = FVector::ZeroVector;
		FVector Angular = FVector::ZeroVector;
		FVector Pivot = FVector::ZeroVector;
		double Fov = 0.0;
		double Focus = 0.0;
	};

	double Weight(double Time) const;
	FDreamCameraPose Evaluate(const FDreamCameraPose& Target, double Time, double BlendWeight) const;
	void RecordMotion(const FDreamCameraPose& Previous, double Seconds);

	FDreamCameraPose Output;
	FDreamCameraPose Origin;
	FDreamCameraPose PreviousTarget;
	FMotion Velocity;
	FMotion Launch;
	TArray<float> Samples;
	FVector2D Handle1 = FVector2D::ZeroVector;
	FVector2D Handle2 = FVector2D::ZeroVector;
	EDreamCameraBlend Mode = EDreamCameraBlend::Smooth;
	double Response = 7.0;
	double Duration = 0.0;
	double Elapsed = 0.0;
	float Alpha = 1.0f;
	bool bInitialized = false;
	bool bFramePivot = false;
	bool bHasMotion = false;
	bool bCarry = false;
};
