#include "DreamCameraSessionTests.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DreamCameraComponent.h"
#include "DreamCameraNodes.h"
#include "DreamCameraTake.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

namespace DreamCameraBoundaryTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	FDreamCameraContext Frame(int64 Number, double X = 0.)
	{
		FDreamCameraContext Input;
		Input.Frame = Number;
		Input.Origin.X = X;
		Input.DeltaSeconds = 1.f / 16.f;
		return Input;
	}

	UDreamCameraRig* AddShot(UDreamCameraAsset* Asset, FName Key, double Height)
	{
		auto* Rig = NewObject<UDreamCameraRig>(Asset);
		Rig->Name = Key;
		Rig->Enter.Duration = 0.f;
		auto* Pivot = NewObject<UDreamCameraPivotNode>(Rig);
		Pivot->Offset = FVector(0., 0., Height);
		Rig->Nodes.Add(Pivot);
		Asset->Rigs.Add(Rig);
		return Rig;
	}

	UDreamCameraAsset* MakeAsset(double Height = 0.)
	{
		auto* Asset = NewObject<UDreamCameraAsset>();
		Asset->bCollision = false;
		Asset->DefaultRig = TEXT("Main");
		AddShot(Asset, Asset->DefaultRig, Height);
		return Asset;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBoundaryInlineTest,
	"DreamCamera.Boundary.InlineExecutors", DreamCameraBoundaryTests::Flags)
bool FDreamCameraBoundaryInlineTest::RunTest(const FString&)
{
	using namespace DreamCameraBoundaryTests;
	auto* Asset = MakeAsset();
	auto* Main = Asset->FindRig(Asset->DefaultRig);
	FString Error;
	TestTrue(TEXT("Plain rig validates"), Asset->ValidateGraph(Error));
	Main->Nodes.Add(NewObject<UDreamCameraSessionProbe>(Main));
	TestFalse(TEXT("Executor cannot bypass its mask as a rig node"), Asset->ValidateGraph(Error));
	TestFalse(TEXT("Inline rig rejection explains the error"), Error.IsEmpty());
	Main->Nodes.Pop();

	auto* Slot = NewObject<UDreamCameraSlotNode>(Main);
	Slot->Slot = TEXT("Lens");
	Main->Nodes.Add(Slot);
	Slot->Defaults.Add(NewObject<UDreamCameraFOVNode>(Slot));
	TestTrue(TEXT("Ordinary slot defaults validate"), Asset->ValidateGraph(Error));
	Slot->Defaults.Add(NewObject<UDreamCameraSessionProbe>(Slot));
	TestFalse(TEXT("Slot defaults cannot smuggle an executor into the graph"), Asset->ValidateGraph(Error));
	TestFalse(TEXT("Inline slot rejection explains the error"), Error.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBoundaryMaskTest,
	"DreamCamera.Boundary.UnknownWriteMask", DreamCameraBoundaryTests::Flags)
bool FDreamCameraBoundaryMaskTest::RunTest(const FString&)
{
	using namespace DreamCameraBoundaryTests;
	auto* Asset = MakeAsset();
	auto* Main = Asset->FindRig(Asset->DefaultRig);
	auto* Slot = NewObject<UDreamCameraSlotNode>(Main);
	Slot->Slot = TEXT("Lens");
	Slot->bAllowReplacement = true;
	Main->Nodes.Add(Slot);
	auto* Lens = NewObject<UDreamCameraFOVNode>(Slot);
	Lens->FieldOfView = 67.f;
	Slot->Defaults.Add(Lens);
	auto* Hook = NewObject<UDreamCameraSessionProbe>(Asset);
	Hook->Stage = EDreamCameraStage::Named;
	Hook->Slot = Slot->Slot;
	Hook->bReplaceDefault = true;
	Hook->WriteMask = 32;
	Asset->Executors.Add(Hook);
	auto* Observer = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install named hook"), Observer->SetCameraAsset(Asset)))
	{
		return false;
	}
	const auto Result = Observer->EvaluateCamera(Frame(1));
	TestTrue(TEXT("Camera still evaluates"), Result.bValid);
	TestEqual(TEXT("An unknown bit cannot suppress the default lens"), Result.Gameplay.FieldOfView, 67.f);
	TestTrue(TEXT("Unknown bit grants no other pose writes"), Result.Gameplay.Location.IsNearlyZero() &&
		Result.Gameplay.Pivot.IsNearlyZero() && Result.Gameplay.Rotation.IsNearlyZero() &&
		Result.Gameplay.FocusDistance == 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBoundaryCutTest,
	"DreamCamera.Boundary.InstantTransitionTake", DreamCameraBoundaryTests::Flags)
bool FDreamCameraBoundaryCutTest::RunTest(const FString&)
{
	using namespace DreamCameraBoundaryTests;
	auto* Asset = MakeAsset();
	auto* High = AddShot(Asset, TEXT("High"), 200.);
	auto* Observer = NewObject<UDreamCameraComponent>();
	auto* Take = NewObject<UDreamCameraTake>();
	if (!TestTrue(TEXT("Install shots"), Observer->SetCameraAsset(Asset)))
	{
		return false;
	}
	Observer->EvaluateCamera(Frame(10));
	TestTrue(TEXT("Capture first sample"), Take->Capture(Observer));
	TestFalse(TEXT("Steady shot has no cut"), Observer->EvaluateCamera(Frame(11, 10.)).bCut);
	TestTrue(TEXT("Capture before change"), Take->Capture(Observer));
	TestTrue(TEXT("Request immediate change"), Observer->RequestRig(Observer, High->Name).IsValid());
	const auto Change = Observer->EvaluateCamera(Frame(12, 20.));
	TestTrue(TEXT("Immediate shot is active"), Change.bValid && Change.MainRig == High->Name);
	TestTrue(TEXT("A zero duration transition marks the output cut"), Change.bCut);
	TestTrue(TEXT("Capture shot change"), Take->Capture(Observer));
	TestFalse(TEXT("Cut lasts only one sample"), Observer->EvaluateCamera(Frame(13, 30.)).bCut);
	TestTrue(TEXT("Capture after change"), Take->Capture(Observer));
	for (const bool bVisual : {false, true})
	{
		FDreamCameraPose Pose;
		TestTrue(TEXT("Hold the previous view right up to the cut"), Take->SamplePose(1.99, bVisual, Pose) &&
			Pose.Location.Equals(FVector(10., 0., 0.)));
		TestTrue(TEXT("Show the new shot on the cut"), Take->SamplePose(2., bVisual, Pose) &&
			Pose.Location.Equals(FVector(20., 0., 200.)));
		TestTrue(TEXT("Interpolation resumes immediately after the cut"), Take->SamplePose(2.5, bVisual, Pose) &&
			Pose.Location.Equals(FVector(25., 0., 200.)));
		TArray<FVector> Path;
		TArray<int32> Starts;
		Take->GetTrajectory(bVisual, Path, Starts);
		TestTrue(TEXT("Split trajectory only at the new shot"), Path.Num() == 4 && Starts.Num() == 2 &&
			Starts[0] == 0 && Starts[1] == 2 && Path[1].Z == 0. && Path[2].Z == 200.);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBoundaryReplayTest,
	"DreamCamera.Boundary.StrictReplayFrame", DreamCameraBoundaryTests::Flags)
bool FDreamCameraBoundaryReplayTest::RunTest(const FString&)
{
	using namespace DreamCameraBoundaryTests;
	auto* Asset = MakeAsset();
	Asset->bCollision = true;
	Asset->Collision.bPredict = false;
	auto* Main = Asset->FindRig(Asset->DefaultRig);
	auto* Boom = NewObject<UDreamCameraBoomNode>(Main);
	Boom->Length = 100.f;
	Main->Nodes.Add(Boom);
	auto* Live = NewObject<UDreamCameraComponent>();
	auto* Replay = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install replay pair"), Live->SetCameraAsset(Asset) && Replay->SetCameraAsset(Asset)))
	{
		return false;
	}
	auto Clear = [](const FVector&, const FVector&, float) { return -1.f; };
	const auto First = Frame(1, 20.);
	Live->EvaluateWithSweep(First, Clear);
	const auto Queries = Live->GetLastSweeps();
	if (!TestTrue(TEXT("First strict replay commits a real sweep"), !Queries.IsEmpty() &&
		Replay->ReplayCamera(First, Queries).bValid))
	{
		return false;
	}
	TestFalse(TEXT("Matching stream cannot replay the same frame"), Replay->ReplayCamera(First, Queries).bValid);
	TestFalse(TEXT("Empty stream cannot return a cached result"), Replay->ReplayCamera(First, {}).bValid);
	auto Altered = Queries;
	Altered[0].To.Y += 10.;
	TestFalse(TEXT("Malformed duplicate is rejected"), Replay->ReplayCamera(First, Altered).bValid);
	TestFalse(TEXT("New inputs cannot reuse the same frame"), Replay->ReplayCamera(Frame(1, 999.), {}).bValid);
	TestTrue(TEXT("Rejections preserve the committed input and queries"),
		Replay->GetLastContext().Origin == First.Origin && Replay->GetLastSweeps().Num() == Queries.Num());
	const auto Next = Frame(2, 40.);
	const auto Expected = Live->EvaluateWithSweep(Next, Clear);
	const auto Actual = Replay->ReplayCamera(Next, Live->GetLastSweeps());
	TestTrue(TEXT("Next replay succeeds after duplicate rejection"), Expected.bValid && Actual.bValid &&
		Actual.Frame == 2 && Actual.Gameplay.Location.Equals(Expected.Gameplay.Location));

	auto* NoCollision = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install observer without sweeps"), NoCollision->SetCameraAsset(MakeAsset())))
	{
		return false;
	}
	TestTrue(TEXT("Empty query stream is valid for a new frame"), NoCollision->ReplayCamera(First, {}).bValid);
	TestFalse(TEXT("Even a valid empty query stream cannot repeat a frame"), NoCollision->ReplayCamera(First, {}).bValid);
	TestTrue(TEXT("Empty stream can resume on the next frame"), NoCollision->ReplayCamera(Next, {}).bValid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBoundaryAssetTest,
	"DreamCamera.Boundary.DirectAssetAssignment", DreamCameraBoundaryTests::Flags)
bool FDreamCameraBoundaryAssetTest::RunTest(const FString&)
{
	using namespace DreamCameraBoundaryTests;
	auto* A = MakeAsset(30.);
	auto* B = MakeAsset(170.);
	auto* Observer = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install first asset"), Observer->SetCameraAsset(A)))
	{
		return false;
	}
	const auto Before = Observer->EvaluateCamera(Frame(5));
	TestTrue(TEXT("Initial rig height"), Before.bValid && Before.Gameplay.Location.Z == 30.);
	auto* Snapshot = Observer->CaptureSnapshot();
	if (!TestNotNull(TEXT("Capture first asset snapshot"), Snapshot))
	{
		return false;
	}
	Observer->CameraAsset = B;
	const auto After = Observer->EvaluateCamera(Frame(6));
	TestTrue(TEXT("Same key resolves against the directly assigned asset immediately"), After.bValid &&
		After.MainRig == Before.MainRig && After.Gameplay.Location.Z == 170.);
	TestFalse(TEXT("Old asset history cannot be restored"), Observer->RestoreSnapshot(Snapshot));
	TestTrue(TEXT("Rejected restore preserves the new asset result"), Observer->GetLastResult().Frame == 6 &&
		Observer->GetLastResult().Gameplay.Location.Z == 170.);
	return true;
}

#endif
