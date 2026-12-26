#pragma once

#include "CoreMinimal.h"
#include "DreamCameraComponent.h"
#include "DreamCameraTake.generated.h"

USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraTakeFrame
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Recording")
	FDreamCameraContext Context;

	UPROPERTY(BlueprintReadOnly, Category="Recording")
	FDreamCameraResult Result;

	UPROPERTY(BlueprintReadOnly, Category="Recording")
	TArray<FDreamCameraSweep> Sweeps;
};

USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraReplayReport
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Recording")
	int32 MatchedFrames = 0;

	/** Original context frame, or -1 for success or a session-level error. */
	UPROPERTY(BlueprintReadOnly, Category="Recording")
	int64 FailedFrame = -1;

	UPROPERTY(BlueprintReadOnly, Category="Recording")
	double MaxDistanceCm = 0.;

	UPROPERTY(BlueprintReadOnly, Category="Recording")
	double MaxAngleDegrees = 0.;

	UPROPERTY(BlueprintReadOnly, Category="Recording")
	float MaxBlendError = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Recording")
	FString Error;
};

/** Explicit in-memory recording of one observer. No ticking or world time changes. */
UCLASS(BlueprintType, Transient)
class DREAMCAMERA_API UDreamCameraTake : public UObject
{
	GENERATED_BODY()

public:
	/** Configure an empty take. Zero accepts variable steps. A positive step validates, never retimes. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera|Recording")
	bool Configure(int32 MaxFrames, float FixedStepSeconds = 0.f);

	/** Read the last committed context, result and sweep stream, once per consecutive frame. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera|Recording")
	bool Capture(UDreamCameraComponent* Observer);

	UFUNCTION(BlueprintPure, Category="Dream Camera|Recording")
	int32 NumFrames() const { return Frames.Num(); }

	/** Return a copy by zero-based sample index, independent of the original frame number. */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="Dream Camera|Recording")
	bool GetFrame(int32 Index, FDreamCameraTakeFrame& OutFrame) const;

	/** Sample a fractional index. Hold the earlier pose until the first sample of a cut. */
	UFUNCTION(BlueprintPure, Category="Dream Camera|Recording")
	bool SamplePose(double Index, bool bVisual, FDreamCameraPose& OutPose) const;

	/** One eye position per sample. Never connect a segment start to the preceding point. */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="Dream Camera|Recording")
	void GetTrajectory(bool bVisual, TArray<FVector>& Locations, TArray<int32>& SegmentStarts) const;

	/** Supply a separate observer prepared at the start state. Restore it after success or failure. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera|Recording")
	bool VerifyReplay(UDreamCameraComponent* Observer, FDreamCameraReplayReport& Report);

	/** Release all frames and detach the recording source. Preserve the configured limits. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera|Recording")
	void Clear();

private:
	UPROPERTY()
	TArray<FDreamCameraTakeFrame> Frames;

	UPROPERTY()
	TWeakObjectPtr<UDreamCameraComponent> Source;

	UPROPERTY()
	int32 Limit = 3600;

	UPROPERTY()
	float FixedStep = 0.f;

	bool bVerifying = false;
};
