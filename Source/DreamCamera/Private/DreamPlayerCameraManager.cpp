#include "DreamPlayerCameraManager.h"

#include "DreamCameraComponent.h"
#include "Engine/World.h"
#include "EngineGlobals.h"
#include "GameFramework/PlayerController.h"

UDreamCameraComponent* ADreamPlayerCameraManager::FindObserver(AActor* Subject) const
{
	return Observers.FindRef(Subject);
}

void ADreamPlayerCameraManager::UpdateViewTargetInternal(FTViewTarget& OutVT,float DeltaTime)
{
	// Keep lens metadata, post processing and projection conventions supplied
	// by the target. The regular manager still applies modifiers exactly once.
	Super::UpdateViewTargetInternal(OutVT,DeltaTime);
	AActor* Subject=OutVT.Target;
	for (auto It=Observers.CreateIterator();It;++It)
	{
		AActor* Object=It.Key().Get();
		if (!Object || (Object!=Subject && Object!=ViewTarget.Target && Object!=PendingViewTarget.Target))
			It.RemoveCurrent();
	}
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
		return;
	}
	// Frame ownership stays with the manager, even for a blueprint provider.
	Input.Frame=int64(GFrameCounter);
	Input.DeltaSeconds=DeltaTime;
	Input.bCut|=bGameCameraCutThisFrame;
	if (!View)
	{
		View=NewObject<UDreamCameraComponent>(this,NAME_None,RF_Transient);
		Observers.Add(Subject,View);
	}
	if (View->CameraAsset!=Asset && !View->SetCameraAsset(Asset)) return;
	const auto Result=View->EvaluateWithSweep(Input,[&](const FVector& A,const FVector& B,float Radius)
	{
		FHitResult Hit;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(DreamCameraObserver),false,Subject);
		const bool bHit=Radius>0.f
			? GetWorld()->SweepSingleByChannel(Hit,A,B,FQuat::Identity,View->TraceChannel,FCollisionShape::MakeSphere(Radius),Query)
			: GetWorld()->LineTraceSingleByChannel(Hit,A,B,View->TraceChannel,Query);
		return bHit ? (Hit.bStartPenetrating ? 0.f : Hit.Distance) : -1.f;
	});
	if (Result.bValid) View->ApplyToView(OutVT.POV);
}

void ADreamPlayerCameraManager::EndPlay(const EEndPlayReason::Type Reason)
{
	Observers.Reset();
	Super::EndPlay(Reason);
}
