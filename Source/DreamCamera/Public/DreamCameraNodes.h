#pragma once

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "DreamCameraNode.h"
#include "DreamCameraNodes.generated.h"

UENUM(BlueprintType)
enum class EDreamCameraRotationSource : uint8
{
	Control,
	Facing,
	Fixed,
	Incoming,
	Aim
};

/** Starts a view at the subject origin. RotationOffset is local to the selected frame. */
UCLASS(BlueprintType, EditInlineNew, meta=(DisplayName="Pivot"))
class DREAMCAMERA_API UDreamCameraPivotNode : public UDreamCameraNode
{
	GENERATED_BODY()

public:
	/** Use Target as the pivot origin while bHasTarget is true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Pivot")
	bool bUseTarget = false;

	/** World-space offset in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Pivot")
	FVector Offset = FVector(0., 0., 80.);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Pivot")
	EDreamCameraRotationSource RotationSource = EDreamCameraRotationSource::Control;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Pivot")
	FRotator RotationOffset = FRotator::ZeroRotator;

	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) override;
	virtual void ResetState_Implementation() override {}
};

/** Translates the current view, optionally translating its orbit center with it. */
UCLASS(BlueprintType, EditInlineNew, meta=(DisplayName="Offset"))
class DREAMCAMERA_API UDreamCameraOffsetNode : public UDreamCameraNode
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offset")
	FVector Offset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offset")
	bool bLocalSpace = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offset")
	bool bMovePivot = false;

	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) override;
	virtual void ResetState_Implementation() override {}
};

/** Rebuilds the eye position from the current pivot and view orientation. */
UCLASS(BlueprintType, EditInlineNew, meta=(DisplayName="Boom"))
class DREAMCAMERA_API UDreamCameraBoomNode : public UDreamCameraNode
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Boom", meta=(ClampMin="0", Units="cm"))
	float Length = 300.f;

	/** Optional scalar overriding Length in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Boom")
	FName LengthScalar = NAME_None;

	/** Local camera offset in cm, including shoulder and shoulder-height adjustments. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Boom")
	FVector SocketOffset = FVector::ZeroVector;

	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) override;
	virtual void ResetState_Implementation() override {}
};

UCLASS(BlueprintType, EditInlineNew, meta=(DisplayName="Set Field of View"))
class DREAMCAMERA_API UDreamCameraFOVNode : public UDreamCameraNode
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lens", meta=(ClampMin="1", ClampMax="175"))
	float FieldOfView = 90.f;

	/** Optional scalar overriding horizontal field of view in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lens")
	FName FOVScalar = NAME_None;

	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) override;
	virtual void ResetState_Implementation() override {}
};

/** Advances both the eye and pivot by a bounded prediction of subject travel. */
UCLASS(BlueprintType, EditInlineNew, meta=(DisplayName="Velocity Lead"))
class DREAMCAMERA_API UDreamCameraVelocityLeadNode : public UDreamCameraNode
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lead", meta=(ClampMin="0", Units="s"))
	float LeadSeconds = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lead", meta=(ClampMin="0", Units="cm"))
	float MaxDistance = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lead")
	bool bPlanar = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lead")
	bool bUseAcceleration = false;

	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) override;
	virtual void ResetState_Implementation() override {}
};

/** Adds lens and dolly adjustments sampled at the subject's speed in cm/s. */
UCLASS(BlueprintType, EditInlineNew, meta=(DisplayName="Speed Response"))
class DREAMCAMERA_API UDreamCameraSpeedResponseNode : public UDreamCameraNode
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Response")
	FRuntimeFloatCurve FOVDelta;

	/** Positive values pull back along the view axis in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Response")
	FRuntimeFloatCurve Pullback;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Response")
	bool bPlanar = true;

	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) override;
	virtual void ResetState_Implementation() override {}
};

/** Frames an explicit world-space point in a symmetric horizontal-FOV perspective view. */
UCLASS(BlueprintType, EditInlineNew, meta=(DisplayName="Look At"))
class DREAMCAMERA_API UDreamCameraLookAtNode : public UDreamCameraNode
{
	GENERATED_BODY()

public:
	/** Normalized coordinates measured from the top left. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Composition")
	FVector2D ScreenPoint = FVector2D(0.5, 0.5);

	/** Half extents of the allowed rectangle, in normalized screen coordinates. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Composition")
	FVector2D DeadZone = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Composition", meta=(ClampMin="0", ClampMax="1"))
	float Weight = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Composition")
	bool bSetFocusDistance = false;

	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) override;
	virtual void ResetState_Implementation() override {}
};

/** Frame-rate independent half-life filters. A zero half-life passes the input through. */
UCLASS(BlueprintType, EditInlineNew, meta=(DisplayName="Damping"))
class DREAMCAMERA_API UDreamCameraDampingNode : public UDreamCameraNode
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damping", meta=(ClampMin="0", Units="s"))
	float PositionHalfLife = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damping", meta=(ClampMin="0", Units="s"))
	float RotationHalfLife = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damping", meta=(ClampMin="0", Units="s"))
	float FOVHalfLife = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damping")
	bool bDampPivot = true;

	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) override;
	virtual void ResetState_Implementation() override;

private:
	// Checkpoint duplication must serialize the live history. The observer
	// evaluates temporary instances and never advances the authored template.
	UPROPERTY()
	bool bInitialized = false;

	UPROPERTY()
	FDreamCameraPose Previous;
};

/** Turns only the view around Context.Up. Manual look has priority. */
UCLASS(BlueprintType, EditInlineNew, meta=(DisplayName="Recenter"))
class DREAMCAMERA_API UDreamCameraRecenterNode : public UDreamCameraNode
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recenter", meta=(ClampMin="0", Units="s"))
	float IdleDelay = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recenter", meta=(ClampMin="0", Units="s"))
	float HalfLife = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recenter", meta=(ClampMin="0"))
	float MaxDegreesPerSecond = 120.f;

	/** Follow planar movement instead of subject facing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recenter")
	bool bUseVelocity = false;

	/** Suppresses acquisition at low planar speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recenter", meta=(ClampMin="0"))
	float MinSpeed = 0.f;

	/** Optional strength multiplier in [0, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recenter")
	FName StrengthScalar = NAME_None;

	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) override;
	virtual void ResetState_Implementation() override;

private:
	UPROPERTY()
	double YawOffset = 0.;
};

/** Deterministic local translation and rotation noise, reset on cuts. */
UCLASS(BlueprintType, EditInlineNew, meta=(DisplayName="Noise"))
class DREAMCAMERA_API UDreamCameraNoiseNode : public UDreamCameraNode
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Noise")
	FVector TranslationAmplitude = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Noise")
	FRotator RotationAmplitude = FRotator(0.25, 0.15, 0.1);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Noise", meta=(ClampMin="0"))
	float Frequency = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Noise", meta=(ClampMin="0"))
	float Amplitude = 1.f;

	/** Optional multiplier. Drive this with a short envelope for impacts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Noise")
	FName AmplitudeScalar = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Noise")
	int32 Seed = 0;

	virtual void Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose) override;
	virtual void ResetState_Implementation() override;

private:
	UPROPERTY()
	double Phase = 0.;
};
