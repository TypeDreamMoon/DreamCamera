#include "DreamCameraComponent.h"

#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "DreamCameraState.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
// Evaluations, request mutations and object duplication are game-thread only.
// Never recycle tokens when rolling an observer back to a bookmark.
FDreamCameraHandle NextToken()
{
	check(IsInGameThread());
	static int64 Next=0;
	FDreamCameraHandle Result;
	Result.Id=++Next;
	return Result;
}

bool IsStageValid(const UDreamCameraExecutor& Hook)
{
	return Hook.Stage!=EDreamCameraStage::Named || !Hook.Slot.IsNone();
}
}

UDreamCameraComponent::UDreamCameraComponent()
{
	PrimaryComponentTick.bCanEverTick=false;
}

void UDreamCameraComponent::BeginPlay()
{
	Super::BeginPlay();
	if (CameraAsset && !State) SetCameraAsset(CameraAsset);
}

void UDreamCameraComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	State=nullptr;
	BoundAsset=nullptr;
	++Revision;
	Super::EndPlay(Reason);
}

bool UDreamCameraComponent::SetCameraAsset(UDreamCameraAsset* Asset)
{
	if (bEvaluating || !IsValid(Asset)) return false;
	FString Error;
	if (!Asset->ValidateGraph(Error)) return false;
	TGuardValue<bool> Guard(bEvaluating,true);
	UDreamCameraState* Fresh=NewObject<UDreamCameraState>(this,NAME_None,RF_Transient);
	Fresh->Initialize(*Asset);
	CameraAsset=Asset;
	BoundAsset=Asset;
	State=Fresh;
	++Revision;
	return true;
}

bool UDreamCameraComponent::HasCurrentState() const
{
	return State && IsValid(BoundAsset) && CameraAsset==BoundAsset;
}

bool UDreamCameraComponent::Ready()
{
	return !bEvaluating && (HasCurrentState() || SetCameraAsset(CameraAsset));
}

void UDreamCameraComponent::ResetCamera()
{
	if (Ready())
	{
		TGuardValue<bool> Guard(bEvaluating,true);
		State->Prune();
		State->ResetHistory();
	}
}

FDreamCameraHandle UDreamCameraComponent::RequestRig(UObject* Owner,FName Rig,int32 Priority,EDreamCameraLayer Layer)
{
	if (!IsValid(Owner) || !Ready() || !CameraAsset->FindRig(Rig) ||
		uint8(Layer)>uint8(EDreamCameraLayer::Visual)) return {};
	TGuardValue<bool> Guard(bEvaluating,true);
	State->Prune();
	auto& Request=State->Requests.AddDefaulted_GetRef();
	Request.Handle=NextToken();
	Request.Owner=Owner;
	Request.Priority=Priority;
	Request.Layer=Layer;
	State->Compile(*CameraAsset,Rig,Request.Pass);
	const auto Token=Request.Handle;
	// Ascending order for composition. Last main request wins ties.
	State->Requests.StableSort([](const auto& A,const auto& B){return A.Priority<B.Priority;});
	return Token;
}

FDreamCameraHandle UDreamCameraComponent::PlayModifier(UObject* Owner,FName Rig,float Weight,float Duration,
	float FadeIn,float FadeOut,int32 Priority,EDreamCameraLayer Layer)
{
	if (Layer==EDreamCameraLayer::Main || !FMath::IsFinite(Weight) || !FMath::IsFinite(Duration) ||
		!FMath::IsFinite(FadeIn) || !FMath::IsFinite(FadeOut)) return {};
	const auto Token=RequestRig(Owner,Rig,Priority,Layer);
	if (!Token.IsValid()) return {};
	for (auto& Request : State->Requests)
	{
		if (Request.Handle==Token)
		{
			Request.Weight=FMath::Clamp(Weight,0.f,1.f);
			Request.Duration=FMath::Max(0.f,Duration);
			Request.FadeIn=FMath::Max(0.f,FadeIn);
			Request.FadeOut=FMath::Max(0.f,FadeOut);
			break;
		}
	}
	return Token;
}

bool UDreamCameraComponent::SetRequestWeight(FDreamCameraHandle Handle,float Weight)
{
	if (!Ready() || !Handle.IsValid() || !FMath::IsFinite(Weight)) return false;
	for (auto& Request : State->Requests)
		if (Request.Handle==Handle && Request.Owner.IsValid() && Request.Layer!=EDreamCameraLayer::Main)
		{
			Request.Weight=FMath::Clamp(Weight,0.f,1.f);
			return true;
		}
	return false;
}

bool UDreamCameraComponent::ReplaceRig(FDreamCameraHandle Handle,FName Rig)
{
	if (!Ready() || !Handle.IsValid() || !CameraAsset->FindRig(Rig)) return false;
	for (auto& Request : State->Requests)
		if (Request.Handle==Handle && Request.Owner.IsValid())
		{
			if (Request.Pass.Key==Rig) return true;
			TGuardValue<bool> Guard(bEvaluating,true);
			State->Compile(*CameraAsset,Rig,Request.Pass);
			Request.Age=0.f;
			return true;
		}
	return false;
}

bool UDreamCameraComponent::ReleaseRequest(FDreamCameraHandle Handle)
{
	if (!Ready() || !Handle.IsValid()) return false;
	const int32 Count=State->Requests.RemoveAll([Handle](const auto& E){return E.Handle==Handle;});
	return Count>0 || State->Hooks.RemoveAll([Handle](const auto& E){return E.Handle==Handle;})>0;
}

int32 UDreamCameraComponent::ReleaseOwner(UObject* Owner)
{
	if (!IsValid(Owner) || !Ready()) return 0;
	const auto Owned=[Owner](const auto& E){return E.Owner.Get()==Owner;};
	return State->Requests.RemoveAll(Owned)+State->Hooks.RemoveAll(Owned);
}

FDreamCameraHandle UDreamCameraComponent::RegisterExecutor(UObject* Owner,UDreamCameraExecutor* Executor)
{
	if (!IsValid(Owner) || !IsValid(Executor) || !IsStageValid(*Executor) || !Ready()) return {};
	TGuardValue<bool> Guard(bEvaluating,true);
	auto& Hook=State->Hooks.AddDefaulted_GetRef();
	Hook.Owner=Owner;
	Hook.Executor=DuplicateObject(Executor,State.Get());
	Hook.Executor->ResetState();
	Hook.Handle=NextToken();
	const auto Token=Hook.Handle;
	State->SortHooks();
	return Token;
}

bool UDreamCameraComponent::SetNodeEnabled(FName Label,bool bEnabled)
{
	if (!Ready() || Label.IsNone()) return false;
	State->Enabled.Add(Label,bEnabled);
	return true;
}

FDreamCameraResult UDreamCameraComponent::GetLastResult() const
{
	return HasCurrentState() ? State->Result : FDreamCameraResult{};
}

FDreamCameraContext UDreamCameraComponent::GetLastContext() const
{
	return HasCurrentState() ? State->LastInput : FDreamCameraContext{};
}

TArray<FDreamCameraSweep> UDreamCameraComponent::GetLastSweeps() const
{
	return HasCurrentState() ? State->Queries : TArray<FDreamCameraSweep>{};
}

TArray<FDreamCameraNodeSample> UDreamCameraComponent::GetNodeSamples() const
{
	return HasCurrentState() ? State->Samples : TArray<FDreamCameraNodeSample>{};
}

TArray<FName> UDreamCameraComponent::GetActiveStack() const
{
	return HasCurrentState() ? State->Stack : TArray<FName>{};
}

UDreamCameraSnapshot* UDreamCameraComponent::CaptureSnapshot()
{
	if (!Ready()) return nullptr;
	auto* Bookmark=NewObject<UDreamCameraSnapshot>(this,NAME_None,RF_Transient);
	Bookmark->Observer=this;
	Bookmark->Revision=Revision;
	Bookmark->Saved=State->Clone(Bookmark);
	return Bookmark;
}

bool UDreamCameraComponent::RestoreSnapshot(UDreamCameraSnapshot* Snapshot)
{
	if (!Ready() || !IsValid(Snapshot) || !Snapshot->Saved || Snapshot->Observer.Get()!=this ||
		Snapshot->Revision!=Revision) return false;
	State=Snapshot->Saved->Clone(this);
	State->Prune();
	return true;
}

void UDreamCameraComponent::SetTraceSubject(AActor* Subject)
{
	if (!bEvaluating) TraceSubject=Subject;
}

float UDreamCameraComponent::SweepWorld(const FVector& Start,const FVector& End,float Radius) const
{
	UWorld* World=GetWorld();
	if (!World) return -1.f;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(DreamCameraSweep),false,GetOwner());
	if (AActor* Subject=TraceSubject.Get(); Subject && Subject!=GetOwner()) Query.AddIgnoredActor(Subject);
	FHitResult Hit;
	const bool bHit=Radius>0.f
		? World->SweepSingleByChannel(Hit,Start,End,FQuat::Identity,TraceChannel,FCollisionShape::MakeSphere(Radius),Query)
		: World->LineTraceSingleByChannel(Hit,Start,End,TraceChannel,Query);
	return bHit ? (Hit.bStartPenetrating ? 0.f : Hit.Distance) : -1.f;
}

FDreamCameraResult UDreamCameraComponent::EvaluateCamera(const FDreamCameraContext& Context)
{
	return EvaluateWithSweep(Context,[this](const FVector& A,const FVector& B,float R){return SweepWorld(A,B,R);});
}

FDreamCameraResult UDreamCameraComponent::EvaluateWithSweep(const FDreamCameraContext& Context,FSweep Trace)
{
	if (!Ready()) return {};
	return Run(*State,Context,Trace);
}

FDreamCameraResult UDreamCameraComponent::PreviewCamera(const FDreamCameraContext& Context)
{
	if (!Ready()) return {};
	TStrongObjectPtr<UDreamCameraState> Scratch(State->Clone(this));
	return Run(*Scratch.Get(),Context,[this](const FVector& A,const FVector& B,float R){return SweepWorld(A,B,R);});
}

FDreamCameraResult UDreamCameraComponent::ReplayCamera(const FDreamCameraContext& Context,const TArray<FDreamCameraSweep>& Sweeps)
{
	// Live evaluation can be read repeatedly. A replay must consume a new
	// sample, otherwise the cached result would bypass sweep verification.
	if (!Ready() || !Context.IsValid() || Context.Frame<=State->Result.Frame) return {};
	int32 Next=0;
	bool bMatch=true;
	auto Match=[&](const FVector& A,const FVector& B,float R)
	{
		if (!Sweeps.IsValidIndex(Next)) { bMatch=false; return 0.f; }
		const auto& Item=Sweeps[Next++];
		bMatch &= Item.From.Equals(A,.001) && Item.To.Equals(B,.001) &&
			FMath::IsNearlyEqual(R,Item.Radius,.0001f) && FMath::IsFinite(Item.Distance);
		return Item.Distance;
	};
	TStrongObjectPtr<UDreamCameraState> Scratch(State->Clone(this));
	const auto Result=Run(*Scratch.Get(),Context,Match);
	if (!Result.bValid || !bMatch || Next!=Sweeps.Num()) return {};
	State=Scratch.Get();
	return Result;
}

bool UDreamCameraComponent::SeedClearance(const FDreamCameraClearanceHistory& History)
{
	return Ready() && !State->Result.bValid && BoundAsset->bCollision && State->Clearance.Seed(History);
}

bool UDreamCameraComponent::GetClearanceHistory(FDreamCameraClearanceHistory& History) const
{
	return HasCurrentState() && State->Result.bValid && BoundAsset->bCollision && State->Clearance.GetHistory(History);
}

bool UDreamCameraComponent::InitializeDefaultNode(FName Label,TFunctionRef<void(UDreamCameraNode&)> Initialize)
{
	if (Label.IsNone() || !Ready() || State->Result.bValid) return false;
	TGuardValue<bool> Guard(bEvaluating,true);
	auto& Main=State->Layers[int32(EDreamCameraLayer::Main)];
	if (Main.Key!=BoundAsset->DefaultRig) State->Compile(*BoundAsset,BoundAsset->DefaultRig,Main);
	for (const auto& Op : Main.Ops)
	{
		if (Op.Node && Op.Node->Label==Label)
		{
			Initialize(*Op.Node.Get());
			return true;
		}
	}
	return false;
}

const UDreamCameraNode* UDreamCameraComponent::FindMainNode(FName Label) const
{
	if (!HasCurrentState() || !State->Result.bValid || Label.IsNone()) return nullptr;
	const FDreamCameraPass* Current=&State->Layers[int32(EDreamCameraLayer::Main)];
	if (State->ActiveId)
	{
		const auto* Lease=State->Requests.FindByPredicate([this](const auto& R){return R.Handle.Id==State->ActiveId;});
		if (!Lease) return nullptr;
		Current=&Lease->Pass;
	}
	for (const auto& Entry : Current->Ops)
		if (Entry.Node && Entry.Node->Label==Label) return Entry.Node.Get();
	return nullptr;
}

bool UDreamCameraComponent::ApplyToView(FMinimalViewInfo& View) const
{
	if (!HasCurrentState() || !State->Result.bValid) return false;
	const auto& Pose=State->Result.Visual;
	View.Location=Pose.Location;
	View.Rotation=Pose.Rotation;
	View.FOV=Pose.FieldOfView;
	if (Pose.FocusDistance>0.f)
	{
		View.PostProcessSettings.bOverride_DepthOfFieldFocalDistance=true;
		View.PostProcessSettings.DepthOfFieldFocalDistance=Pose.FocusDistance;
	}
	return true;
}

bool UDreamCameraComponent::ApplyToCamera(UCameraComponent* Target) const
{
	if (!HasCurrentState() || !State->Result.bValid || !IsValid(Target)) return false;
	const auto& Pose=State->Result.Visual;
	Target->SetWorldLocationAndRotation(Pose.Location,Pose.Rotation);
	Target->SetFieldOfView(Pose.FieldOfView);
	return true;
}
