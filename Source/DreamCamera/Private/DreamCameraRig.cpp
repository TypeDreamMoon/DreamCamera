#include "DreamCameraRig.h"

UDreamCameraRig* UDreamCameraAsset::FindRig(FName Name) const
{
	if (!Name.IsNone())
		for (const auto& Rig : Rigs) if (IsValid(Rig) && Rig->Name==Name) return Rig.Get();
	return nullptr;
}

FDreamCameraTransition UDreamCameraAsset::FindTransition(FName From,FName To) const
{
	for (const auto& Rule : Rules)
		if ((Rule.From.IsNone() || Rule.From==From) && (Rule.To.IsNone() || Rule.To==To))
			return Rule.Transition;
	if (const auto* Old=FindRig(From); Old && Old->bOverrideExit) return Old->Exit;
	if (const auto* New=FindRig(To)) return New->Enter;
	return {};
}

bool UDreamCameraAsset::ValidateGraph(FString& Error) const
{
	Error.Reset();
	auto Fail=[&](const FString& Why){ Error=Why; return false; };
	TSet<FName> Keys;
	for (const auto& Rig : Rigs)
	{
		if (!IsValid(Rig) || Rig->Name.IsNone()) return Fail(TEXT("Missing rig or empty key"));
		if (Keys.Contains(Rig->Name)) return Fail(TEXT("Duplicate rig ")+Rig->Name.ToString());
		Keys.Add(Rig->Name);
	}
	if (!Keys.Contains(DefaultRig)) return Fail(TEXT("Unknown default rig"));
	const auto Known=[&](FName Key){return Key.IsNone() || Keys.Contains(Key);};
	if (!Known(BaseRig) || !Known(GlobalRig) || !Known(VisualRig)) return Fail(TEXT("Unknown persistent layer"));
	for (const auto& Rule : Rules)
		if (!Known(Rule.From) || !Known(Rule.To)) return Fail(TEXT("Unknown rig in transition rule"));
	for (const auto& Hook : Executors)
		if (!IsValid(Hook) || (Hook->Stage==EDreamCameraStage::Named && Hook->Slot.IsNone()))
			return Fail(TEXT("Invalid executor or unnamed extension"));

	// Validate the expanded paths, including nested extension defaults. Bound
	// both depth and fan-out so a valid DAG cannot exhaust memory on load.
	TSet<const UDreamCameraNode*> Path;
	TFunction<bool(const TArray<TObjectPtr<UDreamCameraNode>>&,int32&)> Visit;
	Visit=[&](const TArray<TObjectPtr<UDreamCameraNode>>& Nodes,int32& Count)
	{
		for (const auto& Node : Nodes)
		{
			if (!IsValid(Node)) return Fail(TEXT("Missing camera node"));
			if (Node->IsA<UDreamCameraExecutor>())
				return Fail(TEXT("Executors must use the asset executor list or RegisterExecutor"));
			if (Path.Contains(Node)) return Fail(TEXT("Recursive node or rig inclusion"));
			if (Path.Num()>=32 || ++Count>4096) return Fail(TEXT("Expanded rig exceeds graph budget"));
			Path.Add(Node);
			if (const auto* Include=Cast<UDreamCameraIncludeNode>(Node))
			{
				const auto* Child=FindRig(Include->Rig);
				if (!Child) return Fail(TEXT("Unknown included rig ")+Include->Rig.ToString());
				if (!Visit(Child->Nodes,Count)) return false;
			}
			if (const auto* Slot=Cast<UDreamCameraSlotNode>(Node))
			{
				if (Slot->Slot.IsNone()) return Fail(TEXT("Empty extension name"));
				if (!Visit(Slot->Defaults,Count)) return false;
			}
			Path.Remove(Node);
		}
		return true;
	};
	for (const auto& Rig : Rigs)
	{
		int32 Count=0;
		if (!Visit(Rig->Nodes,Count)) return false;
	}
	return true;
}
