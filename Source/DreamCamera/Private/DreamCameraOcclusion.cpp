#include "DreamCameraOcclusion.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/MeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"

namespace DreamCamera::Occlusion
{
static bool CanFade(const UMeshComponent* Mesh, const UWorld* World)
{
	if (!IsValid(Mesh) || !Mesh->IsRegistered() || Mesh->GetWorld() != World || !Mesh->IsVisible())
	{
		return false;
	}
	const auto* Instances = Cast<UInstancedStaticMeshComponent>(Mesh);
	return !Instances || Instances->GetInstanceCount() == 1;
}

static bool Owns(const FDreamCameraOcclusionSlot& Slot, const UWorld* World)
{
	const UMeshComponent* Mesh = Slot.Mesh.Get();
	return World && !World->bIsTearingDown && Mesh && Mesh->IsRegistered() && Mesh->GetWorld() == World
		&& IsValid(Slot.Instance) && Mesh->OverrideMaterials.IsValidIndex(Slot.Index)
		&& Mesh->OverrideMaterials[Slot.Index] == Slot.Instance;
}

static void Release(const FDreamCameraOcclusionSlot& Slot, const UWorld* World)
{
	if (Owns(Slot, World))
	{
		// Remove our override when the original slot inherited its material from the asset.
		Slot.Mesh->SetMaterial(Slot.Index, IsValid(Slot.SavedOverride) ? Slot.SavedOverride.Get() : nullptr);
	}
}

static void CopyParameters(const FDreamCameraOcclusionSettings& Settings,
	const UMaterialInterface& Source, UMaterialInstanceDynamic& Destination)
{
	if (!Settings.ColorParameter.IsNone())
	{
		FLinearColor Color;
		for (const FName Name : Settings.ColorSources)
		{
			if (Source.GetVectorParameterValue(FMaterialParameterInfo(Name), Color))
			{
				Destination.SetVectorParameterValue(Settings.ColorParameter, Color);
				break;
			}
		}
	}
	for (const FName Name : Settings.ScalarParameters)
	{
		float Value;
		if (Name != Settings.CoverageParameter && Source.GetScalarParameterValue(FMaterialParameterInfo(Name), Value))
		{
			Destination.SetScalarParameterValue(Name, Value);
		}
	}
}
}

float FDreamCameraOcclusionState::Step(bool bOccluding, float DeltaSeconds, const FDreamCameraOcclusionSettings& Settings)
{
	if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.f)
	{
		return Coverage;
	}
	Remaining = bOccluding ? FMath::Max(0.f, Settings.HoldSeconds) : FMath::Max(0.f, Remaining - DeltaSeconds);
	const bool bFade = bOccluding || Remaining > 0.f;
	const float Goal = bFade ? FMath::Clamp(Settings.MinCoverage, 0.f, 1.f) : 1.f;
	const float Rate = bFade ? Settings.FadeOutRate : Settings.FadeInRate;
	Coverage = Rate > 0.f ? FMath::FInterpConstantTo(Coverage, Goal, DeltaSeconds, Rate) : Goal;
	return Coverage;
}

void UDreamCameraOcclusion::Restore()
{
	check(IsInGameThread());
	for (const FDreamCameraOcclusionSlot& Slot : Slots)
	{
		DreamCamera::Occlusion::Release(Slot, ActiveWorld.Get());
	}
	Slots.Reset();
	ActiveWorld.Reset();
	ActiveMaterial.Reset();
	ActiveParameter = NAME_None;
	Coverage = 1.f;
	Affected = 0;
}

void UDreamCameraOcclusion::UpdateForContext(const UObject* WorldContextObject,
	const TArray<UMeshComponent*>& Targets, UMaterialInterface* FadeMaterial, float DeltaSeconds,
	const FDreamCameraOcclusionSettings& Settings)
{
	Update(IsValid(WorldContextObject) ? WorldContextObject->GetWorld() : nullptr,
		Targets, FadeMaterial, DeltaSeconds, Settings);
}

void UDreamCameraOcclusion::Update(UWorld* World, const TArray<UMeshComponent*>& Targets,
	UMaterialInterface* FadeMaterial, float DeltaSeconds, const FDreamCameraOcclusionSettings& Settings)
{
	using namespace DreamCamera::Occlusion;
	check(IsInGameThread());
	const UGameInstance* Game = IsValid(World) ? World->GetGameInstance() : nullptr;
	if (!IsValid(World) || World->bIsTearingDown || (Game && Game->GetNumLocalPlayers() > 1)
		|| !IsValid(FadeMaterial) || FadeMaterial->IsCompiling() || !FadeMaterial->IsComplete()
		|| Settings.CoverageParameter.IsNone() || !FMath::IsFinite(Settings.MinCoverage) || Settings.MinCoverage >= 1.f)
	{
		Restore();
		return;
	}

	if (ActiveWorld.Get() != World || ActiveMaterial.Get() != FadeMaterial || ActiveParameter != Settings.CoverageParameter)
	{
		Restore();
		float Initial;
		if (!FadeMaterial->GetScalarParameterValue(FMaterialParameterInfo(Settings.CoverageParameter), Initial))
		{
			return;
		}
		ActiveWorld = World;
		ActiveMaterial = FadeMaterial;
		ActiveParameter = Settings.CoverageParameter;
	}

	// A dynamic template supplies overrides. The new instance needs the template's parent.
	auto* Template = Cast<UMaterialInstanceDynamic>(FadeMaterial);
	UMaterialInterface* Parent = Template ? Template->Parent.Get() : FadeMaterial;
	if (!IsValid(Parent))
	{
		Restore();
		return;
	}

	TSet<UMeshComponent*> Selection;
	for (UMeshComponent* Mesh : Targets)
	{
		if (CanFade(Mesh, World))
		{
			Selection.Add(Mesh);
		}
	}

	// Reserve an externally replaced slot until this selection ends. Otherwise the next
	// frame's identical hit would immediately hide the other system's new material.
	TSet<TTuple<UMeshComponent*, int32>> Reserved;
	Affected = 0;
	Coverage = 1.f;
	for (int32 I = Slots.Num() - 1; I >= 0; --I)
	{
		FDreamCameraOcclusionSlot& Slot = Slots[I];
		UMeshComponent* Mesh = Slot.Mesh.Get();
		const bool bSelected = Selection.Contains(Mesh);
		if (!CanFade(Mesh, World) || Slot.Index >= Mesh->GetNumMaterials())
		{
			Release(Slot, World);
			Slots.RemoveAtSwap(I);
			continue;
		}
		if (bSelected)
		{
			Reserved.Add(MakeTuple(Mesh, Slot.Index));
		}
		if (!Owns(Slot, World))
		{
			Slot.SavedOverride = nullptr;
			Slot.Instance = nullptr;
			if (!bSelected)
			{
				Slots.RemoveAtSwap(I);
			}
			continue;
		}

		const float Previous = Slot.State.GetCoverage();
		const float Current = Slot.State.Step(bSelected, DeltaSeconds, Settings);
		if (Current >= 1.f)
		{
			Release(Slot, World);
			Slots.RemoveAtSwap(I);
			continue;
		}
		if (Previous != Current)
		{
			Slot.Instance->SetScalarParameterValue(ActiveParameter, Current);
		}
		Coverage = FMath::Min(Coverage, Current);
		++Affected;
	}

	FDreamCameraOcclusionState InitialState;
	const float Initial = InitialState.Step(true, DeltaSeconds, Settings);
	if (Initial >= 1.f)
	{
		return;
	}
	for (UMeshComponent* Mesh : Selection)
	{
		const int32 Count = Mesh->GetNumMaterials();
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Reserved.Contains(MakeTuple(Mesh, Index)))
			{
				continue;
			}
			UMaterialInterface* Source = Mesh->GetMaterial(Index);
			if (!IsValid(Source) || IsTranslucentBlendMode(Source->GetBlendMode())
				|| Source->GetTypedOuter<UDreamCameraOcclusion>())
			{
				continue;
			}
			UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Parent, this);
			if (!Instance)
			{
				continue;
			}
			if (Template)
			{
				Instance->CopyParameterOverrides(Template);
			}
			CopyParameters(Settings, *Source, *Instance);
			Instance->SetScalarParameterValue(ActiveParameter, Initial);
			FDreamCameraOcclusionSlot Slot;
			Slot.Mesh = Mesh;
			Slot.Index = Index;
			Slot.State = InitialState;
			Slot.Instance = Instance;
			if (Mesh->OverrideMaterials.IsValidIndex(Index))
			{
				Slot.SavedOverride = Mesh->OverrideMaterials[Index];
			}
			Mesh->SetMaterial(Index, Instance);
			if (Owns(Slot, World))
			{
				Slots.Add(MoveTemp(Slot));
				Coverage = FMath::Min(Coverage, Initial);
				++Affected;
			}
		}
	}
}
