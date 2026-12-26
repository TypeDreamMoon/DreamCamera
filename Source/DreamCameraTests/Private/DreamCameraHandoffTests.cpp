#include "DreamCameraComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DreamCameraNodes.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

#include <limits>

namespace DreamCameraHandoffTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;
	constexpr float Dt = 1.f / 32.f;
	constexpr float Reach = 300.f;
	constexpr float Padding = 2.f;

	FDreamCameraContext Sample(int64 Index)
	{
		FDreamCameraContext Input;
		Input.Frame = Index;
		Input.DeltaSeconds = Dt;
		Input.Origin = FVector(20., 5. * Index, 40.);
		Input.Velocity = FVector(0., 160., 0.);
		return Input;
	}

	UDreamCameraAsset* MakeAsset(bool bDamping = false)
	{
		auto* Asset = NewObject<UDreamCameraAsset>();
		Asset->bCollision = true;
		Asset->Collision.Padding = Padding;
		Asset->Collision.RetractionHold = 8.f * Dt;
		Asset->Collision.GapHoldSeconds = FVector2D(8. * Dt, 8. * Dt);
		auto* Rig = NewObject<UDreamCameraRig>(Asset);
		Rig->Name = TEXT("Main");
		Asset->DefaultRig = Rig->Name;
		Asset->Rigs.Add(Rig);
		auto* Pivot = NewObject<UDreamCameraPivotNode>(Rig);
		Pivot->Offset = FVector::ZeroVector;
		Rig->Nodes.Add(Pivot);
		if (bDamping)
		{
			auto* Filter = NewObject<UDreamCameraDampingNode>(Rig);
			Filter->Label = TEXT("Follow");
			Filter->PositionHalfLife = Dt;
			Filter->bDampPivot = true;
			Rig->Nodes.Add(Filter);
		}
		auto* Boom = NewObject<UDreamCameraBoomNode>(Rig);
		Boom->Length = Reach;
		Rig->Nodes.Add(Boom);
		return Asset;
	}

	FDreamCameraClearanceHistory Held()
	{
		FDreamCameraClearanceHistory History;
		History.Pivot = Sample(0).Origin;
		History.DesiredOffset = FVector(-Reach, 0., 0.);
		History.Distance = 100.f;
		History.HoldSeconds = 8.f * Dt;
		return History;
	}

	constexpr auto Miss = [](const FVector&, const FVector&, float) { return -1.f; };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraHandoffContinuityTest,
	"DreamCamera.Handoff.ContinuousRecovery", DreamCameraHandoffTests::Flags)
bool FDreamCameraHandoffContinuityTest::RunTest(const FString&)
{
	using namespace DreamCameraHandoffTests;
	auto* Asset = MakeAsset();
	auto* Live = NewObject<UDreamCameraComponent>();
	auto* Next = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install both observers"), Live->SetCameraAsset(Asset) && Next->SetCameraAsset(Asset)))
	{
		return false;
	}
	Live->EvaluateWithSweep(Sample(0), Miss);
	const auto Wall = Live->EvaluateWithSweep(Sample(1),
		[](const FVector&, const FVector&, float) { return 100.f + Padding; });
	TestTrue(TEXT("Real wall retracts the old arm"), Wall.bValid && Wall.bBlocked && Wall.ArmLength == 100.f);
	const auto Gap = Live->EvaluateWithSweep(Sample(2), Miss);
	TestTrue(TEXT("Old arm holds after the wall ends"), !Gap.bBlocked && Gap.ArmLength == 100.f);
	FDreamCameraClearanceHistory Seed;
	if (!TestTrue(TEXT("Export delayed recovery"), Live->GetClearanceHistory(Seed)) ||
		!TestTrue(TEXT("Resume before the new observer's first step"), Next->SeedClearance(Seed)))
	{
		return false;
	}
	TestTrue(TEXT("Export retains the unconstrained ray and remaining delay"), Seed.Pivot == Sample(2).Origin &&
		Seed.DesiredOffset == FVector(-Reach, 0., 0.) && Seed.Distance == 100.f && Seed.HoldSeconds == 7.f * Dt);
	FDreamCameraClearanceHistory A, B;
	TestFalse(TEXT("Import alone is not a committed result"), Next->GetClearanceHistory(B));
	for (int32 Index = 3; Index <= 96; ++Index)
	{
		const auto Reference = Live->EvaluateWithSweep(Sample(Index), Miss);
		const auto Resumed = Next->EvaluateWithSweep(Sample(Index), Miss);
		const FString Message = FString::Printf(TEXT("Continuous collision and view at frame %d"), Index);
		TestTrue(*Message, Reference.bValid && Resumed.bValid && Resumed.bCut == (Index == 3) &&
			Reference.TraceCount == Resumed.TraceCount && Reference.Clearance == Resumed.Clearance &&
			Reference.PredictedLimit == Resumed.PredictedLimit && Reference.bBlocked == Resumed.bBlocked &&
			Reference.ArmLength == Resumed.ArmLength && Reference.Gameplay.Location.Equals(Resumed.Gameplay.Location) &&
			Reference.Visual.Location.Equals(Resumed.Visual.Location) &&
			Live->GetClearanceHistory(A) && Next->GetClearanceHistory(B) && A.Distance == B.Distance &&
			A.HoldSeconds == B.HoldSeconds && A.Pivot == B.Pivot && A.DesiredOffset == B.DesiredOffset);
		if (Index == 3)
		{
			TestTrue(TEXT("First frame predicts from the previous moving pivot"), Resumed.TraceCount > 1);
			TestFalse(TEXT("Cannot reseed an active observer"), Next->SeedClearance(Held()));
		}
		if (Index == 8)
		{
			TestTrue(TEXT("Last held sample"), Resumed.ArmLength == 100.f && B.HoldSeconds == Dt);
		}
		if (Index == 9)
		{
			TestTrue(TEXT("Release begins without snapping"), Resumed.ArmLength > 100.f && Resumed.ArmLength < Reach);
		}
	}
	TestEqual(TEXT("Arm fully recovers"), Next->GetLastResult().ArmLength, Reach);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraHandoffContactTest,
	"DreamCamera.Handoff.LiveContactAndCut", DreamCameraHandoffTests::Flags)
bool FDreamCameraHandoffContactTest::RunTest(const FString&)
{
	using namespace DreamCameraHandoffTests;
	auto* Asset = MakeAsset();
	Asset->Collision.RetractSpeed = 0.f;
	Asset->Collision.bPredict = false;
	auto* Camera = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Seed before first contact"), Camera->SetCameraAsset(Asset) && Camera->SeedClearance(Held())))
	{
		return false;
	}
	const auto Input = Sample(1);
	const auto NearWall = Camera->EvaluateWithSweep(Input,
		[](const FVector&, const FVector&, float) { return 32.f + Padding; });
	const auto Sweeps = Camera->GetLastSweeps();
	TestTrue(TEXT("Imported history never substitutes for a live sweep"), Sweeps.Num() == 1 &&
		Sweeps[0].From == Input.Origin && Sweeps[0].To == Input.Origin + Held().DesiredOffset);
	TestTrue(TEXT("New obstacle bounds the first frame even with zero retraction speed"),
		NearWall.bValid && NearWall.bBlocked && NearWall.Clearance == 32.f && NearWall.ArmLength == 32.f &&
		NearWall.Gameplay.Location == Input.Origin - FVector(32., 0., 0.));
	Camera->ResetCamera();
	TestTrue(TEXT("Reset reopens handoff"), Camera->SeedClearance(Held()));
	auto Cut = Sample(2);
	Cut.bCut = true;
	const auto Jump = Camera->EvaluateWithSweep(Cut, Miss);
	FDreamCameraClearanceHistory History;
	TestTrue(TEXT("Explicit cut clears the imported hold"), Jump.bValid && Jump.bCut && Jump.ArmLength == Reach &&
		Camera->GetClearanceHistory(History) && History.HoldSeconds == 0.f && History.Distance == Reach);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraHandoffNodeTest,
	"DreamCamera.Handoff.InitializeDefaultNode", DreamCameraHandoffTests::Flags)
bool FDreamCameraHandoffNodeTest::RunTest(const FString&)
{
	using namespace DreamCameraHandoffTests;
	auto* Asset = MakeAsset(true);
	Asset->Collision.bPredict = false;
	auto* Camera = NewObject<UDreamCameraComponent>();
	auto* Other = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install shared damping rig"), Camera->SetCameraAsset(Asset) && Other->SetCameraAsset(Asset)))
	{
		return false;
	}
	int32 Calls = 0;
	auto Prime = [&Calls](UDreamCameraNode& Node)
	{
		++Calls;
		FDreamCameraPose Previous;
		Previous.Location = Previous.Pivot = FVector(0., 5., 40.);
		Node.Evaluate(Sample(0), Previous);
	};
	TestFalse(TEXT("Empty label rejected"), Camera->InitializeDefaultNode(NAME_None, Prime));
	TestFalse(TEXT("Missing label rejected"), Camera->InitializeDefaultNode(TEXT("Absent"), Prime));
	TestTrue(TEXT("Warm the observer's damping node"), Camera->InitializeDefaultNode(TEXT("Follow"), Prime));
	TestEqual(TEXT("Only a matching node is initialized"), Calls, 1);
	TestFalse(TEXT("Initialization leaves the frame uncommitted"), Camera->GetLastResult().bValid);

	bool bDuringStep = false;
	bool bAccepted = false;
	const auto First = Camera->EvaluateWithSweep(Sample(1), [&](const FVector&, const FVector&, float)
	{
		bDuringStep = true;
		bAccepted = Camera->InitializeDefaultNode(TEXT("Follow"), Prime);
		return -1.f;
	});
	TestTrue(TEXT("Initialization is guarded during first evaluation"), bDuringStep && !bAccepted);
	TestTrue(TEXT("First evaluation uses the previous pose for one half-life"),
		First.bValid && First.Gameplay.Pivot.Equals(FVector(10., 5., 40.), .001));
	const auto Cold = Other->EvaluateWithSweep(Sample(1), Miss);
	TestTrue(TEXT("Second observer starts cold"), Cold.bValid && Cold.Gameplay.Pivot.Equals(Sample(1).Origin));
	TestFalse(TEXT("Running nodes cannot be initialized again"), Camera->InitializeDefaultNode(TEXT("Follow"), Prime));
	TestEqual(TEXT("Rejected callbacks never execute"), Calls, 1);
	Camera->ResetCamera();
	TestTrue(TEXT("Reset permits initialization"), Camera->InitializeDefaultNode(TEXT("Follow"), Prime));
	auto Cut = Sample(1);
	Cut.bCut = true;
	const auto Fresh = Camera->EvaluateWithSweep(Cut, Miss);
	TestTrue(TEXT("Explicit cut discards node history"), Fresh.bValid && Fresh.Gameplay.Pivot.Equals(Cut.Origin));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraHandoffInvalidTest,
	"DreamCamera.Handoff.RejectedHistory", DreamCameraHandoffTests::Flags)
bool FDreamCameraHandoffInvalidTest::RunTest(const FString&)
{
	using namespace DreamCameraHandoffTests;
	auto* Camera = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Establish a valid seed"), Camera->SetCameraAsset(MakeAsset()) && Camera->SeedClearance(Held())))
	{
		return false;
	}
	const float Invalid = std::numeric_limits<float>::quiet_NaN();
	auto Bad = Held();
	Bad.Distance = 12.f;
	Bad.Pivot.X = Invalid;
	TestFalse(TEXT("Nonfinite pivot"), Camera->SeedClearance(Bad));
	Bad = Held();
	Bad.DesiredOffset.Z = Invalid;
	TestFalse(TEXT("Nonfinite offset"), Camera->SeedClearance(Bad));
	Bad.DesiredOffset = FVector::ZeroVector;
	TestFalse(TEXT("Missing direction"), Camera->SeedClearance(Bad));
	Bad = Held();
	Bad.Distance = -1.f;
	TestFalse(TEXT("Negative distance"), Camera->SeedClearance(Bad));
	Bad.Distance = Invalid;
	TestFalse(TEXT("Nonfinite distance"), Camera->SeedClearance(Bad));
	Bad = Held();
	Bad.HoldSeconds = -1.f;
	TestFalse(TEXT("Negative delay"), Camera->SeedClearance(Bad));
	Bad.HoldSeconds = Invalid;
	TestFalse(TEXT("Nonfinite delay"), Camera->SeedClearance(Bad));
	const auto View = Camera->EvaluateWithSweep(Sample(1), Miss);
	FDreamCameraClearanceHistory History;
	TestTrue(TEXT("Rejected imports leave the valid pending seed intact"), View.bValid && View.ArmLength == 100.f &&
		Camera->GetClearanceHistory(History) && History.HoldSeconds == 7.f * Dt);
	Camera->ResetCamera();
	TestFalse(TEXT("A rejected seed cannot initialize cold history"), Camera->SeedClearance(Bad));
	TestEqual(TEXT("Cold camera remains unrestricted"), Camera->EvaluateWithSweep(Sample(1), Miss).ArmLength, Reach);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraHandoffToggleTest,
	"DreamCamera.Handoff.CollisionToggle", DreamCameraHandoffTests::Flags)
bool FDreamCameraHandoffToggleTest::RunTest(const FString&)
{
	using namespace DreamCameraHandoffTests;
	auto* Asset = MakeAsset();
	Asset->bCollision = false;
	auto* Camera = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install observer with collision disabled"), Camera->SetCameraAsset(Asset)))
	{
		return false;
	}
	TestFalse(TEXT("Cannot seed disabled collision"), Camera->SeedClearance(Held()));
	Asset->bCollision = true;
	TestTrue(TEXT("Enable and seed"), Camera->SeedClearance(Held()));
	TestEqual(TEXT("Arm starts held"), Camera->EvaluateWithSweep(Sample(1), Miss).ArmLength, 100.f);
	FDreamCameraClearanceHistory History;
	TestTrue(TEXT("Hold active before disabling collision"), Camera->GetClearanceHistory(History) && History.HoldSeconds > 0.f);
	Asset->bCollision = false;
	const auto Off = Camera->EvaluateWithSweep(Sample(2), Miss);
	TestTrue(TEXT("Disabled collision stops probing and restores full reach"),
		Off.bValid && Off.TraceCount == 0 && Off.ArmLength == Reach);
	TestFalse(TEXT("Disabled observer exports no history"), Camera->GetClearanceHistory(History));
	Asset->bCollision = true;
	TestFalse(TEXT("Enabling alone cannot resurrect a stale hold"), Camera->GetClearanceHistory(History));
	const auto On = Camera->EvaluateWithSweep(Sample(3), Miss);
	TestTrue(TEXT("Reenabled collision starts from a fresh sweep"), On.bValid && On.TraceCount == 1 &&
		On.ArmLength == Reach && Camera->GetClearanceHistory(History) && History.Distance == Reach &&
		History.HoldSeconds == 0.f && History.Pivot == Sample(3).Origin);
	return true;
}

#endif
