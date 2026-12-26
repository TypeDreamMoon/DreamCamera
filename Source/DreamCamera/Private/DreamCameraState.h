#pragma once

#include "DreamCameraComponent.h"
#include "DreamCameraState.generated.h"

USTRUCT()
struct FDreamCameraInstruction
{
	GENERATED_BODY()
	UPROPERTY()
	TObjectPtr<UDreamCameraNode> Node;
	// End of the default branch of a named slot, or the next instruction.
	UPROPERTY()
	int32 Next=0;
};

USTRUCT()
struct FDreamCameraPass
{
	GENERATED_BODY()
	UPROPERTY()
	FName Key;
	UPROPERTY()
	TArray<FDreamCameraInstruction> Ops;
};

USTRUCT()
struct FDreamCameraLease
{
	GENERATED_BODY()
	UPROPERTY()
	TWeakObjectPtr<UObject> Owner;
	UPROPERTY()
	FDreamCameraHandle Handle;
	UPROPERTY()
	EDreamCameraLayer Layer=EDreamCameraLayer::Main;
	UPROPERTY()
	int32 Priority=0;
	UPROPERTY()
	FDreamCameraPass Pass;
	UPROPERTY()
	float Weight=1.f;
	UPROPERTY()
	float Age=0.f;
	UPROPERTY()
	float Duration=0.f;
	UPROPERTY()
	float FadeIn=0.f;
	UPROPERTY()
	float FadeOut=0.f;
};

USTRUCT()
struct FDreamCameraExtension
{
	GENERATED_BODY()
	UPROPERTY()
	TWeakObjectPtr<UObject> Owner;
	UPROPERTY()
	FDreamCameraHandle Handle;
	UPROPERTY()
	TObjectPtr<UDreamCameraExecutor> Executor;
};

/** Runtime storage is transient as a whole. Inner fields remain serializable
 * to support DuplicateObject bookmarks, including state on script overrides. */
UCLASS(Transient)
class UDreamCameraState final : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY()
	TObjectPtr<UDreamCameraDirector> Director;
	UPROPERTY()
	TArray<FDreamCameraExtension> Hooks;
	UPROPERTY()
	TArray<FDreamCameraLease> Requests;
	UPROPERTY()
	TArray<FDreamCameraPass> Layers;
	UPROPERTY()
	TMap<FName,bool> Enabled;
	UPROPERTY()
	FDreamCameraResult Result;
	UPROPERTY()
	FDreamCameraContext LastInput;
	UPROPERTY()
	TArray<FDreamCameraSweep> Queries;
	UPROPERTY()
	TArray<FDreamCameraNodeSample> Samples;
	UPROPERTY()
	TArray<FName> Stack;
	UPROPERTY()
	int64 ActiveId=0;

	FDreamCameraBlendState Blend;
	FDreamCameraClearanceState Clearance;

	UDreamCameraState* Clone(UObject* Parent) const;
	void Compile(const UDreamCameraAsset& Asset, FName Rig, FDreamCameraPass& Pass);
	void Initialize(const UDreamCameraAsset& Asset);
	void Prune();
	void ResetHistory();
	void SortHooks();
};
