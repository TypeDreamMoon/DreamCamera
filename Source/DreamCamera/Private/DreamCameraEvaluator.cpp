#include "DreamCameraState.h"
#include "HAL/PlatformTime.h"

namespace
{
using ELayer=EDreamCameraLayer;
using EStage=EDreamCameraStage;
using EField=EDreamCameraFields;
constexpr int32 WritableFields=int32(EField::Location)|int32(EField::Pivot)|int32(EField::Rotation)
	|int32(EField::FieldOfView)|int32(EField::FocusDistance);

FDreamCameraPose Mix(const FDreamCameraPose& A,const FDreamCameraPose& B,float Weight)
{
	if (Weight>=1.f) return B;
	if (!(Weight>0.f)) return A;
	FDreamCameraPose R;
	R.Pivot=FMath::Lerp(A.Pivot,B.Pivot,Weight);
	R.Location=FMath::Lerp(A.Location,B.Location,Weight);
	R.Rotation=FQuat::Slerp(A.Rotation.Quaternion(),B.Rotation.Quaternion(),Weight).Rotator();
	R.FieldOfView=FMath::Lerp(A.FieldOfView,B.FieldOfView,Weight);
	R.FocusDistance=FMath::Lerp(A.FocusDistance,B.FocusDistance,Weight);
	return R;
}

struct FCameraRun
{
	UDreamCameraState& State;
	const FDreamCameraContext& In;
	bool bProfile;
	ELayer Layer=ELayer::Base;
	FDreamCameraPose Pose;

	bool Enabled(const UDreamCameraNode& Node) const
	{
		if (const auto* Flag=State.Enabled.Find(Node.Label)) return *Flag;
		return Node.bEnabled;
	}

	void Execute(UDreamCameraNode& Node,const UDreamCameraExecutor* Hook=nullptr)
	{
		const double Start=bProfile ? FPlatformTime::Seconds() : 0.;
		const FDreamCameraPose Before=Pose;
		// Capture the grant before user code runs, including script overrides.
		const int32 Grant=Hook ? Hook->WriteMask : 0;
		const float Weight=Hook ? Hook->Weight : 1.f;
		Node.Evaluate(In,Pose);
		Pose.Sanitize(Before);
		if (Hook)
		{
			auto Allows=[Grant](EDreamCameraFields Field){return (Grant & int32(Field))!=0;};
			if (!Allows(EDreamCameraFields::Location)) Pose.Location=Before.Location;
			if (!Allows(EDreamCameraFields::Pivot)) Pose.Pivot=Before.Pivot;
			if (!Allows(EDreamCameraFields::Rotation)) Pose.Rotation=Before.Rotation;
			if (!Allows(EDreamCameraFields::FieldOfView)) Pose.FieldOfView=Before.FieldOfView;
			if (!Allows(EDreamCameraFields::FocusDistance)) Pose.FocusDistance=Before.FocusDistance;
			Pose=Mix(Before,Pose,Weight);
		}
		if (bProfile)
		{
			auto& Sample=State.Samples.AddDefaulted_GetRef();
			Sample.Name=Node.Label.IsNone() ? Node.GetClass()->GetFName() : Node.Label;
			Sample.Layer=Layer;
			Sample.bExecutor=Hook!=nullptr;
			Sample.Microseconds=float((FPlatformTime::Seconds()-Start)*1.e6);
		}
	}

	bool Match(const FDreamCameraExtension& Entry,EStage Stage,FName Slot) const
	{
		const auto* X=Entry.Executor.Get();
		return X && Enabled(*X) && FMath::IsFinite(X->Weight) && X->Weight>0.f && X->Stage==Stage &&
			(Stage!=EStage::Named || Slot==X->Slot);
	}

	void Hooks(EStage Stage,FName Slot=NAME_None)
	{
		for (auto& Entry : State.Hooks)
			if (Match(Entry,Stage,Slot)) Execute(*Entry.Executor,Entry.Executor);
	}

	void Range(const FDreamCameraPass& Pass,int32 Begin,int32 End)
	{
		for (int32 I=Begin;I<End;)
		{
			const auto& Op=Pass.Ops[I];
			auto* Node=Op.Node.Get();
			const int32 Next=Op.Next;
			if (Node && Enabled(*Node))
			{
				if (auto* Slot=Cast<UDreamCameraSlotNode>(Node))
				{
					const bool bReplace=Slot->bAllowReplacement && State.Hooks.ContainsByPredicate([&](const auto& Hook)
					{
						return Match(Hook,EStage::Named,Slot->Slot) && Hook.Executor->bReplaceDefault
							&& (Hook.Executor->WriteMask & WritableFields)!=0;
					});
					if (!bReplace) Range(Pass,I+1,Next);
					Hooks(EStage::Named,Slot->Slot);
				}
				else if (Node->IsA<UDreamCameraIncludeNode>()) Range(Pass,I+1,Next);
				else if (!Node->IsA<UDreamCameraExecutor>()) Execute(*Node);
			}
			I=Next;
		}
	}

	void Apply(const FDreamCameraPass& Pass,float Weight=1.f)
	{
		if (Pass.Key.IsNone() || Weight<=0.f) return;
		State.Stack.Add(Pass.Key);
		const auto Before=Pose;
		Range(Pass,0,Pass.Ops.Num());
		Pose=Mix(Before,Pose,Weight);
	}

	void LayerPass(ELayer Which)
	{
		Layer=Which;
		Apply(State.Layers[uint8(Which)]);
		for (auto& Lease : State.Requests)
		{
			if (Lease.Layer!=Which) continue;
			float Weight=Lease.Weight;
			if (Lease.FadeIn>0.f) Weight*=FMath::SmoothStep(0.f,Lease.FadeIn,Lease.Age+In.DeltaSeconds);
			if (Lease.Duration>0.f && Lease.FadeOut>0.f)
				Weight*=FMath::SmoothStep(0.f,Lease.FadeOut,Lease.Duration-Lease.Age);
			Apply(Lease.Pass,Weight);
		}
	}
};
}

FDreamCameraResult UDreamCameraComponent::Run(UDreamCameraState& S,const FDreamCameraContext& Context,FSweep Trace)
{
	if (!Context.IsValid() || Context.Frame<S.Result.Frame) return {};
	if (Context.Frame==S.Result.Frame) return S.Result;
	TGuardValue<bool> Guard(bEvaluating,true);
	const double Start=FPlatformTime::Seconds();
	S.Prune();
	if (Context.bCut) S.ResetHistory();
	S.Stack.Reset();
	S.Samples.Reset();
	S.Queries.Reset();
	FDreamCameraResult View;
	View.Frame=Context.Frame;
	View.bCut=Context.bCut || !S.Result.bValid;
	View.ControlRotation=Context.ControlRotation;
	View.AimRotation=Context.AimRotation;

	FCameraRun RunFrame{S,Context,bRecordNodes,ELayer::Base,FDreamCameraPose{}};
	auto& Pose=RunFrame.Pose;
	Pose.Pivot=Pose.Location=Context.Origin;
	Pose.Rotation=Context.ControlRotation;
	RunFrame.Hooks(EStage::PreDirector);
	FName Key=S.Director ? S.Director->SelectRig(Context) : NAME_None;
	if (!BoundAsset->FindRig(Key)) Key=BoundAsset->DefaultRig;
	FDreamCameraPass* Main=&S.Layers[uint8(ELayer::Main)];
	int64 RequestId=0;
	for (auto& Request : S.Requests)
	{
		if (Request.Layer==ELayer::Main)
		{
			Main=&Request.Pass;
			Key=Main->Key;
			RequestId=Request.Handle.Id;
		}
	}
	if (Main->Key!=Key) S.Compile(*BoundAsset,Key,*Main);
	if (Main->Key.IsNone()) return {};
	const bool bChanged=RequestId!=S.ActiveId || Key!=S.Result.MainRig;
	if (bChanged && !View.bCut)
	{
		const auto Transition=BoundAsset->FindTransition(S.Result.MainRig,Key);
		// No blending across an instantaneous change of shot, including
		// collision recovery and later interpolation of a recorded take.
		View.bCut=!FMath::IsFinite(Transition.Duration) || Transition.Duration<=0.f;
		if (!View.bCut) S.Blend.Start(Transition);
	}
	View.PreviousRig=bChanged ? S.Result.MainRig : S.Result.PreviousRig;
	View.MainRig=Key;
	S.ActiveId=RequestId;
	RunFrame.Hooks(EStage::PostDirector);
	RunFrame.LayerPass(ELayer::Base);
	RunFrame.Layer=ELayer::Main;
	RunFrame.Apply(*Main);
	RunFrame.Hooks(EStage::PreBlend);
	if (View.bCut) S.Blend.Reset(Pose);
	else Pose=S.Blend.Step(Pose,Context.DeltaSeconds);
	View.BlendAlpha=S.Blend.GetAlpha();
	RunFrame.Hooks(EStage::PostBlend);
	RunFrame.LayerPass(ELayer::Global);
	RunFrame.Hooks(EStage::PreCollision);

	auto Probe=[&](const FVector& From,const FVector& To,float Radius)
	{
		const float Hit=Trace(From,To,Radius);
		auto& Item=S.Queries.AddDefaulted_GetRef();
		Item.From=From;
		Item.To=To;
		Item.Radius=Radius;
		Item.Distance=FMath::IsFinite(Hit) ? Hit : 0.f;
		return Item.Distance;
	};
	const auto& Bounds=BoundAsset->Collision;
	if (BoundAsset->bCollision)
	{
		// The first sample starts a new recording segment, even when a host
		// provided continuous collision history. Explicit cuts always reset it.
		const bool Handoff=!S.Result.bValid && !Context.bCut && S.Clearance.HasHistory();
		const auto Hit=S.Clearance.Solve(Pose.Pivot,Pose.Location,Context.Velocity,Context.DeltaSeconds,
			View.bCut && !Handoff,Bounds,Probe);
		Pose.Location=Hit.Location;
		View.Clearance=Hit.Clear;
		View.PredictedLimit=Hit.Limit;
		View.bBlocked=Hit.bBlocked;
	}
	else
	{
		S.Clearance.Reset();
		View.Clearance=View.PredictedLimit=FVector::Dist(Pose.Pivot,Pose.Location);
	}

	// Late effects may move the lens but may not move the trusted anchor.
	const FVector Anchor=Pose.Pivot;
	auto Recheck=[&](const FVector& LastSafe)
	{
		if (!BoundAsset->bCollision) return;
		Pose.Pivot=Anchor;
		if (Pose.Location.Equals(LastSafe,.0001)) return;
		// A positional modifier can change the ray itself. Report clearance
		// on the ray we actually checked, not the previous desired segment.
		const float Requested=FVector::Dist(Anchor,Pose.Location);
		View.Clearance=Requested;
		if (Requested<=.0001f) return;
		const float Hit=Probe(Anchor,Pose.Location,FMath::Max(0.f,Bounds.Radius));
		if (Hit>=0.f)
		{
			View.Clearance=FMath::Clamp(Hit-FMath::Max(0.f,Bounds.Padding),0.f,Requested);
			Pose.Location=Anchor+(Pose.Location-Anchor).GetClampedToMaxSize(View.Clearance);
			View.bBlocked|=View.Clearance<Requested-.01f;
		}
	};
	const FVector Safe=Pose.Location;
	RunFrame.Hooks(EStage::PostCollision);
	Recheck(Safe);
	View.Gameplay=Pose;
	RunFrame.Layer=ELayer::Visual;
	RunFrame.Hooks(EStage::PreVisual);
	RunFrame.LayerPass(ELayer::Visual);
	RunFrame.Hooks(EStage::PostEvaluate);
	Recheck(View.Gameplay.Location);
	View.Visual=Pose;
	View.ArmLength=FVector::Dist(Pose.Pivot,Pose.Location);
	if (!BoundAsset->bCollision) View.Clearance=View.ArmLength;
	View.TraceCount=S.Queries.Num();
	for (auto& Request : S.Requests) Request.Age+=Context.DeltaSeconds;
	S.LastInput=Context;
	View.EvaluationMicros=float((FPlatformTime::Seconds()-Start)*1.e6);
	View.bValid=View.Gameplay.IsFinite() && View.Visual.IsFinite();
	S.Result=View;
	return View;
}
