#include "DreamCameraOcclusion.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraOcclusionEnvelopeTest, "DreamCamera.Occlusion.Envelope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraOcclusionEnvelopeTest::RunTest(const FString&)
{
	const FDreamCameraOcclusionSettings Settings;
	FDreamCameraOcclusionState State;
	TestEqual(TEXT("Starts visible"), State.GetCoverage(), 1.f);
	TestEqual(TEXT("First contact"), State.Step(true, 0.025f, Settings), 0.7f);
	TestEqual(TEXT("A short gap continues the fade"), State.Step(false, 0.025f, Settings), 0.4f);
	TestEqual(TEXT("Renewed contact clamps at the minimum"), State.Step(true, 0.05f, Settings), 0.025f);
	TestEqual(TEXT("A pause leaves the hold intact"), State.Step(false, 0.f, Settings), 0.025f);
	TestEqual(TEXT("Still held after 80 ms"), State.Step(false, 0.08f, Settings), 0.025f);
	TestEqual(TEXT("First recovery sample"), State.Step(false, 0.01f, Settings), 0.073f);
	TestEqual(TEXT("Recovery reaches full visibility"), State.Step(false, 0.25f, Settings), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraOcclusionReplayTest, "DreamCamera.Occlusion.Replay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraOcclusionReplayTest::RunTest(const FString&)
{
	FDreamCameraOcclusionSettings Settings;
	Settings.MinCoverage = 0.2f;
	Settings.FadeOutRate = 0.f;
	Settings.HoldSeconds = 0.05f;
	Settings.FadeInRate = 2.f;
	FDreamCameraOcclusionState Live;
	TestEqual(TEXT("Instant fade"), Live.Step(true, 0.01f, Settings), 0.2f);
	Live.Step(false, 0.03f, Settings);
	FDreamCameraOcclusionState Playback = Live;
	const bool Hits[] = {false, false, false, true, true, false, false, false, false};
	const float Times[] = {0.01f, 0.02f, 0.05f, 0.01f, 0.02f, 0.04f, 0.02f, 0.05f, 0.05f};
	TArray<float> Samples;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Hits); ++Index)
	{
		Samples.Add(Live.Step(Hits[Index], Times[Index], Settings));
	}
	TestEqual(TEXT("Checkpoint captured the remaining hold"), Samples[1], 0.24f);
	TestEqual(TEXT("Reacquire while recovering"), Samples[3], 0.2f);
	for (int32 Index = 0; Index < Samples.Num(); ++Index)
	{
		TestEqual(TEXT("Replay matches the recorded coverage"), Playback.Step(Hits[Index], Times[Index], Settings), Samples[Index]);
	}
	Playback.Reset();
	Settings.HoldSeconds = 0.f;
	Settings.FadeInRate = 0.f;
	TestEqual(TEXT("Reset"), Playback.GetCoverage(), 1.f);
	TestEqual(TEXT("Zero hold still fades on contact"), Playback.Step(true, 0.01f, Settings), 0.2f);
	TestEqual(TEXT("Zero hold recovers immediately"), Playback.Step(false, 0.01f, Settings), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraOcclusionSlotTest, "DreamCamera.Occlusion.SlotOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraOcclusionSlotTest::RunTest(const FString&)
{
	auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto* Parent = UMaterial::GetDefaultMaterial(MD_Surface);
	if (!TestNotNull(TEXT("Engine cube"), Cube) || !TestNotNull(TEXT("Surface material"), Parent))
	{
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated test world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	AActor* Owner = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Test actor"), Owner))
	{
		return false;
	}
	auto* Mesh = NewObject<UStaticMeshComponent>(Owner);
	Mesh->SetStaticMesh(Cube);
	Mesh->RegisterComponent();
	auto* Batch = NewObject<UInstancedStaticMeshComponent>(Owner);
	Batch->SetStaticMesh(Cube);
	Batch->AddInstance(FTransform::Identity);
	Batch->AddInstance(FTransform(FVector(200., 0., 0.)));
	Batch->RegisterComponent();

	FDreamCameraOcclusionSettings Settings;
	Settings.CoverageParameter = TEXT("VisibilityWeight");
	Settings.ColorParameter = TEXT("MappedTint");
	Settings.ColorSources = {TEXT("OptionalTint"), TEXT("SourceTint")};
	Settings.ScalarParameters = {TEXT("Finish")};
	auto* Template = UMaterialInstanceDynamic::Create(Parent, Owner);
	Template->SetScalarParameterValue(Settings.CoverageParameter, 1.f);
	auto* Original = UMaterialInstanceDynamic::Create(Parent, Owner);
	Original->SetVectorParameterValue(TEXT("SourceTint"), FLinearColor::Blue);
	Original->SetScalarParameterValue(TEXT("Finish"), 0.61f);
	Mesh->SetMaterial(0, Original);
	auto* Observer = NewObject<UDreamCameraOcclusion>(Owner);
	const TArray<UMeshComponent*> Selection = {Mesh, Mesh, Batch, nullptr};
	auto Tick = [&]() { Observer->Update(World, Selection, Template, 0.025f, Settings); };
	Tick();
	TestEqual(TEXT("Duplicate hits and a batch do not add slots"), Observer->GetAffectedSlotCount(), 1);
	TestEqual(TEXT("Minimum coverage"), Observer->GetCoverage(), 0.7f);
	TestTrue(TEXT("Multi-instance mesh untouched"), Batch->GetMaterial(0) == Cube->GetMaterial(0));
	auto* Applied = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0));
	if (!TestTrue(TEXT("Private override"), Applied && Applied != Original && Applied != Template))
	{
		return false;
	}
	FLinearColor Tint;
	float Value;
	TestTrue(TEXT("Color fallback"), Applied->GetVectorParameterValue(FMaterialParameterInfo(Settings.ColorParameter), Tint)
		&& Tint.Equals(FLinearColor::Blue));
	TestTrue(TEXT("Scalar copy"), Applied->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Finish")), Value)
		&& FMath::IsNearlyEqual(Value, 0.61f));
	TestTrue(TEXT("Template remains unchanged"), Template->GetScalarParameterValue(
		FMaterialParameterInfo(Settings.CoverageParameter), Value) && Value == 1.f);
	Observer->Restore();
	TestTrue(TEXT("Original override restored"), Mesh->GetMaterial(0) == Original);
	Mesh->SetMaterial(0, nullptr);
	Tick();
	Observer->Update(World, {}, Template, 0.4f, Settings);
	TestTrue(TEXT("Inherited slot stays inherited"), Mesh->OverrideMaterials[0] == nullptr);

	Tick();
	Mesh->SetMaterial(0, Original);
	Tick();
	Tick();
	TestEqual(TEXT("Sustained selection respects another writer"), Observer->GetAffectedSlotCount(), 0);
	Observer->Restore();
	TestTrue(TEXT("Restoring does not overwrite a replacement"), Mesh->GetMaterial(0) == Original);
	Tick();
	Observer->Update(nullptr, Selection, Template, 0.01f, Settings);
	TestTrue(TEXT("Losing the world releases owned overrides"), Mesh->GetMaterial(0) == Original);
	TestEqual(TEXT("No lingering fade"), Observer->GetCoverage(), 1.f);
	return true;
}

#endif
