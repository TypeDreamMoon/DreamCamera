#include "DreamCameraState.h"
#include "Algo/StableSort.h"

UDreamCameraState* UDreamCameraState::Clone(UObject* Parent) const
{
	auto* Copy=DuplicateObject<UDreamCameraState>(this,Parent);
	Copy->Blend=Blend;
	Copy->Clearance=Clearance;
	return Copy;
}

void UDreamCameraState::Compile(const UDreamCameraAsset& Asset,FName Rig,FDreamCameraPass& Pass)
{
	Pass=FDreamCameraPass{};
	const UDreamCameraRig* Definition=Asset.FindRig(Rig);
	if (!Definition) return;
	Pass.Key=Rig;
	// Flatten references once on activation. Each site gets its own state.
	TFunction<void(const TArray<TObjectPtr<UDreamCameraNode>>&,int32)> Add;
	Add=[&](const TArray<TObjectPtr<UDreamCameraNode>>& Nodes,int32 Depth)
	{
		if (Depth>=32) return;
		for (const auto& Source : Nodes)
		{
			if (!IsValid(Source) || Pass.Ops.Num()>=4096) return;
			const int32 Index=Pass.Ops.AddDefaulted();
			auto* Instance=DuplicateObject<UDreamCameraNode>(Source.Get(),this);
			Pass.Ops[Index].Node=Instance;
			Instance->ResetState();
			if (auto* Inc=Cast<UDreamCameraIncludeNode>(Instance))
			{
				if (const auto* Nested=Asset.FindRig(Inc->Rig)) Add(Nested->Nodes,Depth+1);
			}
			else if (auto* Slot=Cast<UDreamCameraSlotNode>(Instance))
			{
				Add(Slot->Defaults,Depth+1);
				Slot->Defaults.Reset();
			}
			Pass.Ops[Index].Next=Pass.Ops.Num();
		}
	};
	Add(Definition->Nodes,0);
}

void UDreamCameraState::SortHooks()
{
	Algo::StableSort(Hooks,[](const FDreamCameraExtension& A,const FDreamCameraExtension& B)
	{
		return A.Executor->Priority<B.Executor->Priority;
	});
}

void UDreamCameraState::Initialize(const UDreamCameraAsset& Asset)
{
	if (Asset.Director) Director=DuplicateObject(Asset.Director.Get(),this);
	for (const auto& Template : Asset.Executors)
	{
		auto& Entry=Hooks.AddDefaulted_GetRef();
		Entry.Executor=DuplicateObject(Template.Get(),this);
		Entry.Executor->ResetState();
	}
	SortHooks();
	Layers.SetNum(4);
	Compile(Asset,Asset.BaseRig,Layers[0]);
	Compile(Asset,Asset.DefaultRig,Layers[1]);
	Compile(Asset,Asset.GlobalRig,Layers[2]);
	Compile(Asset,Asset.VisualRig,Layers[3]);
}

void UDreamCameraState::Prune()
{
	Requests.RemoveAll([](const FDreamCameraLease& Entry)
	{
		return !Entry.Owner.IsValid() || (Entry.Duration>0.f && Entry.Age>=Entry.Duration);
	});
	Hooks.RemoveAll([](const FDreamCameraExtension& Entry)
	{
		return !IsValid(Entry.Executor) || (Entry.Handle.IsValid() && !Entry.Owner.IsValid());
	});
}

void UDreamCameraState::ResetHistory()
{
	auto Reset=[](FDreamCameraPass& Pass)
	{
		for (auto& Op : Pass.Ops) if (Op.Node) Op.Node->ResetState();
	};
	for (auto& Pass : Layers) Reset(Pass);
	for (auto& Request : Requests) Reset(Request.Pass);
	for (auto& Entry : Hooks) if (Entry.Executor) Entry.Executor->ResetState();
	Blend=FDreamCameraBlendState{};
	Clearance.Reset();
	Result=FDreamCameraResult{};
	LastInput=FDreamCameraContext{};
	Queries.Reset();
	Stack.Reset();
	Samples.Reset();
	ActiveId=0;
}
