#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "DreamCameraBlend.h"
#include "DreamCameraClearance.h"
#include "DreamCameraNode.h"
#include "DreamCameraRig.generated.h"

/** Gameplay chooses a key. Blending and arbitration stay with the observer. */
UCLASS(Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class DREAMCAMERA_API UDreamCameraDirector : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintNativeEvent, Category="Dream Camera")
	FName SelectRig(const FDreamCameraContext& Context);
	virtual FName SelectRig_Implementation(const FDreamCameraContext& Context) { return NAME_None; }
};

UENUM(BlueprintType, meta=(Bitflags,UseEnumValuesAsMaskValuesInEditor="true"))
enum class EDreamCameraFields : uint8
{
	None=0, Location=1, Pivot=2, Rotation=4, FieldOfView=8, FocusDistance=16
};

/** An extension can alter an explicit subset of the evaluated pose. */
UCLASS(Abstract, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class DREAMCAMERA_API UDreamCameraExecutor : public UDreamCameraNode
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Execution")
	EDreamCameraStage Stage = EDreamCameraStage::PostBlend;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Execution")
	int32 Priority = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Execution")
	FName Slot;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Execution")
	bool bReplaceDefault = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Execution", meta=(Bitmask, BitmaskEnum="/Script/DreamCamera.EDreamCameraFields"))
	int32 WriteMask = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Execution", meta=(ClampMin="0",ClampMax="1"))
	float Weight = 1.f;
};

/** A named insertion point. By default, the built-in operations still run. */
UCLASS(DisplayName="Camera extension slot")
class DREAMCAMERA_API UDreamCameraSlotNode : public UDreamCameraNode
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slot")
	FName Slot;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slot")
	bool bAllowReplacement = false;
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadWrite, Category="Slot")
	TArray<TObjectPtr<UDreamCameraNode>> Defaults;
};

/** Inline another rig by key. Every call site receives its own node state. */
UCLASS(DisplayName="Include camera rig")
class DREAMCAMERA_API UDreamCameraIncludeNode : public UDreamCameraNode
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rig")
	FName Rig;
};

UCLASS(BlueprintType, Blueprintable)
class DREAMCAMERA_API UDreamCameraRig : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rig")
	FName Name;
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadWrite, Category="Rig")
	TArray<TObjectPtr<UDreamCameraNode>> Nodes;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Blending")
	FDreamCameraTransition Enter;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Blending")
	bool bOverrideExit = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Blending",meta=(EditCondition="bOverrideExit"))
	FDreamCameraTransition Exit;
};

/** First match wins. Empty names match any source or destination. */
USTRUCT(BlueprintType)
struct DREAMCAMERA_API FDreamCameraRule
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transition")
	FName From;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transition")
	FName To;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transition")
	FDreamCameraTransition Transition;
};

/** Authored configuration. Runtime requests and all state live per observer. */
UCLASS(BlueprintType)
class DREAMCAMERA_API UDreamCameraAsset : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	FName DefaultRig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	TArray<TObjectPtr<UDreamCameraRig>> Rigs;
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadWrite, Category="Camera")
	TObjectPtr<UDreamCameraDirector> Director;
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadWrite, Category="Execution")
	TArray<TObjectPtr<UDreamCameraExecutor>> Executors;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transitions")
	TArray<FDreamCameraRule> Rules;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Layers")
	FName BaseRig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Layers")
	FName GlobalRig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Layers")
	FName VisualRig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Collision")
	bool bCollision = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Collision",meta=(EditCondition="bCollision"))
	FDreamCameraCollisionSettings Collision;

	UFUNCTION(BlueprintPure, Category="Dream Camera")
	UDreamCameraRig* FindRig(FName Name) const;

	UFUNCTION(BlueprintCallable, Category="Dream Camera")
	bool ValidateGraph(FString& Error) const;

	FDreamCameraTransition FindTransition(FName From, FName To) const;
};
