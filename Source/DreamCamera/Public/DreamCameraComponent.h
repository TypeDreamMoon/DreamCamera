#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DreamCameraRig.h"
#include "DreamCameraComponent.generated.h"

class UCameraComponent;
class UDreamCameraState;
class UDreamCameraComponent;
struct FMinimalViewInfo;

USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraSweep
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Query")
	FVector From = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Query")
	FVector To = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Query")
	float Radius=0.f;
	/** Negative distance indicates no blocking hit. */
	UPROPERTY(BlueprintReadOnly, Category="Query")
	float Distance=-1.f;
};

USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraNodeSample
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Debug")
	FName Name;
	UPROPERTY(BlueprintReadOnly, Category="Debug")
	EDreamCameraLayer Layer=EDreamCameraLayer::Main;
	UPROPERTY(BlueprintReadOnly, Category="Debug")
	bool bExecutor=false;
	UPROPERTY(BlueprintReadOnly, Category="Debug")
	float Microseconds=0.f;
};

/** Ephemeral, observer-local bookmark. Keep it in a reflected property while in use. */
UCLASS(Transient, BlueprintType)
class DREAMCAMERA_API UDreamCameraSnapshot final : public UObject
{
	GENERATED_BODY()
	friend class UDreamCameraComponent;
	UPROPERTY()
	TObjectPtr<UDreamCameraState> Saved;
	UPROPERTY()
	TWeakObjectPtr<UDreamCameraComponent> Observer;
	int32 Revision=0;
};

/** A synchronous, explicitly stepped camera. Reading the result never advances time. */
UCLASS(Blueprintable, ClassGroup=Camera, meta=(BlueprintSpawnableComponent))
class DREAMCAMERA_API UDreamCameraComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UDreamCameraComponent();

	/** Reassigning a different asset rebuilds the observer on the next step.
	 * After editing a recipe in place, call SetCameraAsset to recompile it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dream Camera")
	TObjectPtr<UDreamCameraAsset> CameraAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dream Camera")
	TEnumAsByte<ECollisionChannel> TraceChannel=ECC_Camera;

	/** Observers hosted on a manager can also ignore their target during
	 * both live evaluation and preview. Null restores the owner-only filter. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	void SetTraceSubject(AActor* Subject);

	/** Per-node timings can be disabled without changing evaluation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dream Camera")
	bool bRecordNodes=false;

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	bool SetCameraAsset(UDreamCameraAsset* Asset);

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	FDreamCameraResult EvaluateCamera(const FDreamCameraContext& Context);

	/** Evaluate against a throwaway copy, including requests and temporal nodes. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	FDreamCameraResult PreviewCamera(const FDreamCameraContext& Context);

	/** Strict replay requires a newer frame and validates every query before committing. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	FDreamCameraResult ReplayCamera(const FDreamCameraContext& Context, const TArray<FDreamCameraSweep>& Sweeps);

	UFUNCTION(BlueprintPure, Category="Dream Camera")
	FDreamCameraResult GetLastResult() const;

	/** Last accepted sample, including host-provided values. Check GetLastResult().bValid first. */
	UFUNCTION(BlueprintPure, Category="Dream Camera")
	FDreamCameraContext GetLastContext() const;

	UFUNCTION(BlueprintPure, Category="Dream Camera")
	TArray<FDreamCameraSweep> GetLastSweeps() const;

	UFUNCTION(BlueprintPure, Category="Dream Camera")
	TArray<FDreamCameraNodeSample> GetNodeSamples() const;

	UFUNCTION(BlueprintPure, Category="Dream Camera")
	TArray<FName> GetActiveStack() const;

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	UDreamCameraSnapshot* CaptureSnapshot();

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	bool RestoreSnapshot(UDreamCameraSnapshot* Snapshot);

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	FDreamCameraHandle RequestRig(UObject* Owner, FName Rig, int32 Priority=0,
		EDreamCameraLayer Layer=EDreamCameraLayer::Main);

	/** A temporary contribution with an optional envelope. Duration <= 0 holds until released. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	FDreamCameraHandle PlayModifier(UObject* Owner, FName Rig, float Weight=1.f, float Duration=0.f,
		float FadeIn=0.f, float FadeOut=0.f, int32 Priority=0, EDreamCameraLayer Layer=EDreamCameraLayer::Visual);

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	bool SetRequestWeight(FDreamCameraHandle Handle,float Weight);

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	bool ReplaceRig(FDreamCameraHandle Handle,FName Rig);

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	bool ReleaseRequest(FDreamCameraHandle Handle);

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	int32 ReleaseOwner(UObject* Owner);

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	FDreamCameraHandle RegisterExecutor(UObject* Owner, UDreamCameraExecutor* Executor);

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	bool SetNodeEnabled(FName Label, bool bEnabled);

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	void ResetCamera();

	/** Optional commit. This component never calls SetControlRotation. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	bool ApplyToCamera(UCameraComponent* Target) const;

	/** Optional handoff from another camera. Accepted before the first step or after ResetCamera. */
	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	bool SeedClearance(const FDreamCameraClearanceHistory& History);

	UFUNCTION(BlueprintPure, Category="Dream Camera")
	bool GetClearanceHistory(FDreamCameraClearanceHistory& History) const;

	/** Initialize an idle default main node before the first sample. A cut discards its history.
	 * Use only for copying node-specific values, never retain the mutable reference. */
	bool InitializeDefaultNode(FName Label, TFunctionRef<void(UDreamCameraNode&)> Initialize);

	/** Last evaluation's main pass. For inspecting node-specific readouts only. */
	const UDreamCameraNode* FindMainNode(FName Label) const;
	bool ApplyToView(FMinimalViewInfo& View) const;
	using FSweep=TFunctionRef<float(const FVector&,const FVector&,float)>;
	FDreamCameraResult EvaluateWithSweep(const FDreamCameraContext& Context, FSweep Trace);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UDreamCameraState> State;

	UPROPERTY(Transient)
	TObjectPtr<UDreamCameraAsset> BoundAsset;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> TraceSubject;

	int32 Revision=0;
	bool bEvaluating=false;
	bool HasCurrentState() const;
	bool Ready();
	FDreamCameraResult Run(UDreamCameraState& Session, const FDreamCameraContext& Context, FSweep Trace);
	float SweepWorld(const FVector& Start, const FVector& End, float Radius) const;
};
