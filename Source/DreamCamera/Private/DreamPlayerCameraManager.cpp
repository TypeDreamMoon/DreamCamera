#include "DreamPlayerCameraManager.h"

#include "DreamCameraComponent.h"
#include "EngineGlobals.h"
#include "GameFramework/PlayerController.h"

UDreamCameraComponent* ADreamPlayerCameraManager::FindObserver(AActor* Subject) const
{
	UDreamCameraComponent* Observer=Observers.FindRef(Subject);
	return IsValid(Observer) ? Observer : nullptr;
}

void ADreamPlayerCameraManager::PruneObservers(bool bReleaseAll)
{
	for (auto It=Observers.CreateIterator();It;++It)
	{
		auto* Subject=It.Key().Get();
		auto* Observer=It.Value().Get();
		if (!bReleaseAll && Subject && IsValid(Observer) &&
			(Subject==ViewTarget.Target || Subject==PendingViewTarget.Target)) continue;
		It.RemoveCurrent();
		// An actor also retains unregistered components through its owned component set.
		if (IsValid(Observer)) Observer->DestroyComponent();
	}
}

void ADreamPlayerCameraManager::DoUpdateCamera(float DeltaTime)
{
	Super::DoUpdateCamera(DeltaTime);
	// Camera actors bypass UpdateViewTargetInternal. Wait until the engine has
	// resolved both sides of a transition, including a locked outgoing target.
	PruneObservers(false);
}

void ADreamPlayerCameraManager::UpdateViewTargetInternal(FTViewTarget& OutVT,float DeltaTime)
{
	// Keep lens metadata, post processing and projection conventions supplied
	// by the target. The regular manager still applies modifiers exactly once.
	Super::UpdateViewTargetInternal(OutVT,DeltaTime);
	AActor* Subject=OutVT.Target;
	if (!IsValid(Subject) || !Subject->GetClass()->ImplementsInterface(UDreamCameraSubject::StaticClass())) return;
	auto* PC=GetOwningPlayerController();
	FDreamCameraContext Input;
	Input.Origin=Subject->GetActorLocation();
	Input.Facing=Subject->GetActorRotation();
	Input.ControlRotation=PC ? PC->GetControlRotation() : Input.Facing;
	Input.AimRotation=Input.ControlRotation;
	Input.Velocity=Subject->GetVelocity();
	Input.bCut=bGameCameraCutThisFrame;
	Input.AspectRatio=OutVT.POV.AspectRatio>0.f ? OutVT.POV.AspectRatio : 16.f/9.f;
	Input.Frame=int64(GFrameCounter);
	Input.DeltaSeconds=DeltaTime;
	auto* View=FindObserver(Subject);
	if (View && View->GetLastResult().Frame==Input.Frame)
	{
		View->ApplyToView(OutVT.POV);
		return;
	}
	UDreamCameraAsset* Asset=IDreamCameraSubject::Execute_DescribeCamera(Subject,PC,Input);
	if (!IsValid(Asset))
	{
		Observers.Remove(Subject);
		if (IsValid(View)) View->DestroyComponent();
		return;
	}
	// Frame ownership stays with the manager, even for a blueprint provider.
	Input.Frame=int64(GFrameCounter);
	Input.DeltaSeconds=DeltaTime;
	Input.bCut|=bGameCameraCutThisFrame;
	if (!IsValid(View))
	{
		View=NewObject<UDreamCameraComponent>(this,NAME_None,RF_Transient);
		View->SetTraceSubject(Subject);
		Observers.Add(Subject,View);
	}
	if (View->CameraAsset!=Asset && !View->SetCameraAsset(Asset)) return;
	const auto Result=View->EvaluateCamera(Input);
	if (Result.bValid) View->ApplyToView(OutVT.POV);
}

void ADreamPlayerCameraManager::EndPlay(const EEndPlayReason::Type Reason)
{
	PruneObservers(true);
	Super::EndPlay(Reason);
}
