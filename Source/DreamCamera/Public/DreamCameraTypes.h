#pragma once

#include "CoreMinimal.h"
#include "DreamCameraTypes.generated.h"

/** World-space centimetres, unscaled horizontal FOV in degrees. */
USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraPose
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	FVector Pivot = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	FRotator Rotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	float FieldOfView = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	float FocusDistance = 0.f;

	bool IsFinite() const
	{
		return !Location.ContainsNaN() && !Rotation.ContainsNaN() && !Pivot.ContainsNaN() &&
			FMath::IsFinite(FieldOfView) && FMath::IsFinite(FocusDistance);
	}

	void Sanitize(const FDreamCameraPose& Fallback)
	{
		if (!IsFinite()) *this=Fallback.IsFinite() ? Fallback : FDreamCameraPose{};
		Rotation.Normalize();
		FieldOfView=FMath::Clamp(FieldOfView,1.f,175.f);
		FocusDistance=FMath::Max(0.f,FocusDistance);
	}
};

/** One immutable sample per observer. Host axes, angles and optional targets are explicit. */
USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraContext
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Time")
	int64 Frame = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Time")
	float DeltaSeconds = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Time")
	bool bCut = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	float AspectRatio = 16.f/9.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Subject")
	FVector Origin = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Subject")
	FRotator Facing = FRotator::ZeroRotator;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Subject")
	FVector Up = FVector::UpVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Subject")
	FVector Velocity = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Subject")
	FVector Acceleration = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Subject")
	bool bGrounded = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
	FRotator ControlRotation = FRotator::ZeroRotator;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
	FRotator AimRotation = FRotator::ZeroRotator;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
	FVector Intent = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
	bool bManualLook = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
	float InputIdleSeconds = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Target")
	bool bHasTarget = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Target")
	FVector Target = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
	TMap<FName,float> Scalars;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
	TMap<FName,FVector> Vectors;

	float Scalar(FName Name, float Fallback=0.f) const
	{
		if (const float* Value=Scalars.Find(Name); Value && FMath::IsFinite(*Value)) return *Value;
		return Fallback;
	}

	bool IsValid() const;
};

UENUM(BlueprintType)
enum class EDreamCameraLayer : uint8
{
	Base, Main, Global, Visual
};

UENUM(BlueprintType)
enum class EDreamCameraStage : uint8
{
	PreDirector, PostDirector, PreBlend, PostBlend, PreCollision, PostCollision, PreVisual, PostEvaluate, Named
};

/** A token is only valid for its issuing instance and request. */
USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraHandle
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	int64 Id = 0;
	bool operator==(const FDreamCameraHandle& Other) const { return Id==Other.Id; }
	bool IsValid() const { return Id>0; }
};

USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraResult
{
	GENERATED_BODY()
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	int64 Frame = -1;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	bool bValid = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	bool bCut = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	FName MainRig;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	FName PreviousRig;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	float BlendAlpha = 1.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	FRotator ControlRotation = FRotator::ZeroRotator;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	FRotator AimRotation = FRotator::ZeroRotator;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	FDreamCameraPose Gameplay;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	FDreamCameraPose Visual;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	float ArmLength = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	float Clearance = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	float PredictedLimit = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	bool bBlocked = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	float EvaluationMicros = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	int32 TraceCount = 0;
};
