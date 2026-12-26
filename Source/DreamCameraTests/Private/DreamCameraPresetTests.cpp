#include "DreamCameraPresets.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DreamCameraComponent.h"
#include "DreamCameraNodes.h"
#include "DreamCameraRig.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraPresetTests, "DreamCamera.Presets.Headless",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraPresetTests::RunTest(const FString&)
{
	FDreamCameraContext Input;
	Input.Frame = 1;
	Input.DeltaSeconds = 1.f / 60.f;
	Input.Origin = FVector(100., 20., 0.);
	Input.Facing = FRotator(0., 90., 0.);
	Input.Velocity = FVector(0., 3000., 0.);
	Input.bHasTarget = true;
	Input.Target = FVector(600., 80., 50.);

	for (EDreamCameraPreset Preset : {EDreamCameraPreset::FirstPerson, EDreamCameraPreset::Shoulder,
		EDreamCameraPreset::TopDown, EDreamCameraPreset::Vehicle, EDreamCameraPreset::OrbitTarget})
	{
		auto* Host = NewObject<UDreamCameraComponent>();
		auto* Asset = UDreamCameraPresets::CreatePreset(Host, Preset);
		if (!TestNotNull(TEXT("Factory returned an asset"), Asset) ||
			!TestTrue(TEXT("One rig"), Asset->Rigs.Num() == 1 && IsValid(Asset->Rigs[0].Get())))
		{
			return false;
		}
		FString Error;
		if (!Asset->ValidateGraph(Error))
		{
			AddError(FString::Printf(TEXT("Invalid %s graph: %s"), *Asset->DefaultRig.ToString(), *Error));
			return false;
		}
		const auto* Rig = Asset->Rigs[0].Get();
		TestTrue(TEXT("Named default"), !Rig->Name.IsNone() && Asset->DefaultRig == Rig->Name);
		TestTrue(TEXT("Asset owned by caller"), Asset->GetOuter() == Host && Asset->HasAnyFlags(RF_Transient));
		TestTrue(TEXT("Owned rig"), Rig->GetOuter() == Asset && Rig->HasAnyFlags(RF_Transient));
		for (const auto& Node : Rig->Nodes)
		{
			TestTrue(TEXT("Inline transient node"), Node && Node->GetOuter() == Rig && Node->HasAnyFlags(RF_Transient));
		}
		const bool bExpectCollision = Preset != EDreamCameraPreset::FirstPerson && Preset != EDreamCameraPreset::TopDown;
		TestEqual(TEXT("Preset collision default"), Asset->bCollision, bExpectCollision);
		Asset->bCollision = false; // Isolate pose evaluation from scene queries.
		Host->SetCameraAsset(Asset);
		const FDreamCameraResult Result = Host->EvaluateCamera(Input);
		TestTrue(TEXT("Valid gameplay view"), Result.bValid && Result.Gameplay.IsFinite());
		const FDreamCameraPose& View = Result.Gameplay;
		const double Distance = FVector::Distance(View.Location, View.Pivot);
		switch (Preset)
		{
		case EDreamCameraPreset::FirstPerson:
			TestTrue(TEXT("Eye at supplied origin"), View.Location.Equals(Input.Origin));
			TestTrue(TEXT("Aim from control"), View.Rotation.Equals(Input.ControlRotation));
			TestEqual(TEXT("First-person FOV"), View.FieldOfView, 90.f);
			break;
		case EDreamCameraPreset::Shoulder:
			TestTrue(TEXT("Right shoulder"), View.Location.Equals(Input.Origin + FVector(-300., 35., 90.)));
			TestEqual(TEXT("Shoulder FOV"), View.FieldOfView, 80.f);
			break;
		case EDreamCameraPreset::TopDown:
			TestTrue(TEXT("Elevated fixed azimuth"), View.Rotation.Equals(FRotator(-65., 45., 0.), 0.001));
			TestTrue(TEXT("Top-down radius"), FMath::IsNearlyEqual(Distance, 1200., 0.001));
			break;
		case EDreamCameraPreset::Vehicle:
			TestTrue(TEXT("Velocity lead"), View.Pivot.Equals(Input.Origin + FVector(0., 180., 80.), 0.001));
			TestTrue(TEXT("Following heading"), View.Rotation.Equals(FRotator(-12., 90., 0.), 0.001));
			TestTrue(TEXT("Speed pullback"), FMath::IsNearlyEqual(Distance, 610., 0.001));
			TestEqual(TEXT("Speed widening"), View.FieldOfView, 88.f);
			break;
		case EDreamCameraPreset::OrbitTarget:
			TestTrue(TEXT("Target pivot"), View.Pivot.Equals(Input.Target));
			TestTrue(TEXT("Orbit radius"), FMath::IsNearlyEqual(Distance, 400., 0.001));
			TestTrue(TEXT("Target focus"), FMath::IsNearlyEqual(View.FocusDistance, 400.f, 0.001f));
			break;
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraPresetCopiesTest, "DreamCamera.Presets.Isolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraPresetCopiesTest::RunTest(const FString&)
{
	auto* A = UDreamCameraPresets::CreatePreset(nullptr, EDreamCameraPreset::Shoulder);
	auto* B = UDreamCameraPresets::CreatePreset(nullptr, EDreamCameraPreset::Shoulder);
	if (!A || !B || A->Rigs.IsEmpty() || B->Rigs.IsEmpty() || !A->Rigs[0] || !B->Rigs[0] ||
		A->Rigs[0]->Nodes.IsEmpty() || B->Rigs[0]->Nodes.IsEmpty())
	{
		AddError(TEXT("Missing shoulder preset data"));
		return false;
	}
	TestTrue(TEXT("Distinct graphs"), A != B && A->Rigs[0] != B->Rigs[0]);
	TestTrue(TEXT("Transient fallback outer"), A->GetOuter() == GetTransientPackage());
	auto* PivotA = Cast<UDreamCameraPivotNode>(A->Rigs[0]->Nodes[0].Get());
	auto* PivotB = Cast<UDreamCameraPivotNode>(B->Rigs[0]->Nodes[0].Get());
	if (!TestNotNull(TEXT("First pivot"), PivotA) || !TestNotNull(TEXT("Second pivot"), PivotB))
	{
		return false;
	}
	PivotA->Offset.Z += 100.;
	TestTrue(TEXT("Edits remain local"), PivotB->Offset.Z == 80.);

	auto* HostA = NewObject<UDreamCameraComponent>();
	auto* HostB = NewObject<UDreamCameraComponent>();
	A->bCollision = B->bCollision = false;
	HostA->SetCameraAsset(A);
	HostB->SetCameraAsset(B);
	FDreamCameraContext Input;
	Input.Frame = 1;
	Input.DeltaSeconds = 1.f / 60.f;
	Input.Scalars.Add(TEXT("ArmLength"), 200.f);
	Input.Scalars.Add(TEXT("FOV"), 72.f);
	const auto ViewA = HostA->EvaluateCamera(Input);
	const auto ViewB = HostB->EvaluateCamera(Input);
	TestTrue(TEXT("Two gameplay outputs"), ViewA.bValid && ViewB.bValid);
	TestTrue(TEXT("Edited instance"), ViewA.Gameplay.Location.Equals(FVector(-200., 35., 190.)));
	TestTrue(TEXT("Unchanged instance"), ViewB.Gameplay.Location.Equals(FVector(-200., 35., 90.)));
	TestEqual(TEXT("Scalar lens override"), ViewB.Gameplay.FieldOfView, 72.f);
	return true;
}

#endif
