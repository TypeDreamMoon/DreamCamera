#include "DreamCameraTake.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DreamCameraNodes.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

namespace DreamCameraTakeTests
{
	static constexpr float Step = 1.f / 16.f;

	static FDreamCameraContext Sample(int64 Frame, double X = 0.)
	{
		FDreamCameraContext Input;
		Input.Frame = Frame;
		Input.DeltaSeconds = Step;
		Input.Origin.X = X;
		return Input;
	}

	static UDreamCameraComponent* MakeObserver(bool bTrace = false, float Length = 100.f, float FOV = 90.f)
	{
		auto* Camera = NewObject<UDreamCameraComponent>();
		auto* Asset = NewObject<UDreamCameraAsset>(Camera);
		auto* Main = NewObject<UDreamCameraRig>(Asset);
		Main->Name = TEXT("Main");
		Asset->DefaultRig = Main->Name;
		Asset->Rigs.Add(Main);
		Asset->bCollision = bTrace;
		Asset->Collision.bPredict = false;
		auto* Pivot = NewObject<UDreamCameraPivotNode>(Main);
		Pivot->Offset = FVector::ZeroVector;
		Main->Nodes.Add(Pivot);
		if (bTrace)
		{
			auto* Damping = NewObject<UDreamCameraDampingNode>(Main);
			Damping->PositionHalfLife = Step;
			Main->Nodes.Add(Damping);
			auto* Boom = NewObject<UDreamCameraBoomNode>(Main);
			Boom->Length = Length;
			Boom->LengthScalar = TEXT("Length");
			Main->Nodes.Add(Boom);
		}
		auto* Lens = NewObject<UDreamCameraFOVNode>(Main);
		Lens->FOVScalar = TEXT("Lens");
		Lens->FieldOfView = FOV;
		Main->Nodes.Add(Lens);
		auto* Visual = NewObject<UDreamCameraRig>(Asset);
		Visual->Name = TEXT("Visual");
		Asset->VisualRig = Visual->Name;
		Asset->Rigs.Add(Visual);
		auto* Offset = NewObject<UDreamCameraOffsetNode>(Visual);
		Offset->Offset.Z = 10.;
		Visual->Nodes.Add(Offset);
		Camera->SetCameraAsset(Asset);
		return Camera;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraTakeCaptureTest, "DreamCamera.Take.Capture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraTakeCaptureTest::RunTest(const FString&)
{
	using namespace DreamCameraTakeTests;
	auto* Take = NewObject<UDreamCameraTake>();
	auto* Camera = MakeObserver();
	auto* Other = MakeObserver();
	TestFalse(TEXT("Positive capacity required"), Take->Configure(0));
	TestFalse(TEXT("Negative step rejected"), Take->Configure(2, -Step));
	TestTrue(TEXT("Bounded fixed step"), Take->Configure(2, Step));
	TestFalse(TEXT("No committed result"), Take->Capture(Camera));
	auto Wrong = Sample(9);
	Wrong.DeltaSeconds = Step * .5f;
	Camera->EvaluateCamera(Wrong);
	TestFalse(TEXT("Mismatched step rejected"), Take->Capture(Camera));
	TestTrue(TEXT("No retiming"), Camera->GetLastContext().DeltaSeconds == Wrong.DeltaSeconds);

	auto First = Sample(10, 30.);
	First.DeltaSeconds *= 1.f + 5.e-7f;
	First.Scalars.Add(TEXT("Lens"), 72.f);
	Camera->EvaluateCamera(First);
	Camera->EvaluateCamera(Sample(10, 400.));
	Camera->PreviewCamera(Sample(11, 500.));
	TestTrue(TEXT("Capture committed frame"), Take->Capture(Camera));
	TestFalse(TEXT("Reject duplicate"), Take->Capture(Camera));
	TestFalse(TEXT("Cannot reconfigure mid-take"), Take->Configure(10));
	FDreamCameraTakeFrame Frame;
	TestTrue(TEXT("Committed input survives duplicate and preview"), Take->GetFrame(0, Frame) &&
		Frame.Context.Frame == 10 && Frame.Context.Origin == First.Origin &&
		Frame.Context.DeltaSeconds == First.DeltaSeconds && Frame.Result.Gameplay.FieldOfView == 72.f);
	Frame.Context.Scalars.Reset();
	TestTrue(TEXT("Read returns a copy"), Take->GetFrame(0, Frame) && Frame.Context.Scalar(TEXT("Lens")) == 72.f);
	Other->EvaluateCamera(Sample(11));
	TestFalse(TEXT("Reject mixed observers"), Take->Capture(Other));
	Camera->EvaluateCamera(Sample(12));
	TestFalse(TEXT("Reject skipped frame"), Take->Capture(Camera));
	TestEqual(TEXT("Rejected samples never appended"), Take->NumFrames(), 1);
	Take->Clear();
	TestFalse(TEXT("Cleared take has no frames"), Take->GetFrame(0, Frame));
	TestTrue(TEXT("New source after clear"), Take->Capture(Other));
	Other->EvaluateCamera(Sample(12));
	TestTrue(TEXT("Consecutive frame"), Take->Capture(Other));
	Other->EvaluateCamera(Sample(13));
	TestFalse(TEXT("No overwrite at capacity"), Take->Capture(Other));
	TestTrue(TEXT("Oldest preserved"), Take->GetFrame(0, Frame) && Frame.Result.Frame == 11);
	Take->Clear();
	TestTrue(TEXT("Allow variable steps"), Take->Configure(2));
	Other->EvaluateCamera(Sample(14));
	TestTrue(TEXT("Record normal step"), Take->Capture(Other));
	auto Paused = Sample(15);
	Paused.DeltaSeconds = 0.f;
	Other->EvaluateCamera(Paused);
	TestTrue(TEXT("Retain paused sample"), Take->Capture(Other) && Take->GetFrame(1, Frame) &&
		Frame.Context.DeltaSeconds == 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraTakePreviewTest, "DreamCamera.Take.Preview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraTakePreviewTest::RunTest(const FString&)
{
	using namespace DreamCameraTakeTests;
	auto* Camera = MakeObserver();
	auto* Take = NewObject<UDreamCameraTake>();
	auto A = Sample(41);
	A.ControlRotation.Yaw = 170.;
	A.Scalars.Add(TEXT("Lens"), 70.f);
	auto B = Sample(42, 100.);
	B.ControlRotation.Yaw = -170.;
	auto C = Sample(43, 300.);
	C.bCut = true;
	for (const auto& Input : {A, B, C})
	{
		Camera->EvaluateCamera(Input);
		TestTrue(TEXT("Capture preview input"), Take->Capture(Camera));
	}
	FDreamCameraPose Pose;
	TestFalse(TEXT("Negative index"), Take->SamplePose(-.1, false, Pose));
	TestFalse(TEXT("Past last index"), Take->SamplePose(2.1, false, Pose));
	TestTrue(TEXT("Midpoint and shortest angular path"), Take->SamplePose(.5, false, Pose) &&
		Pose.Location.Equals(FVector(50., 0., 0.)) && Pose.Pivot.Equals(Pose.Location) &&
		Pose.Rotation.Equals(FRotator(0., 180., 0.), .001) && Pose.FieldOfView == 80.f);
	TestTrue(TEXT("Hold previous visual pose before cut"), Take->SamplePose(1.99, true, Pose) &&
		Pose.Location.Equals(FVector(100., 0., 10.)));
	TestTrue(TEXT("Show cut at exact frame"), Take->SamplePose(2., true, Pose) &&
		Pose.Location.Equals(FVector(300., 0., 10.)));
	TArray<FVector> Path;
	TArray<int32> Starts;
	Take->GetTrajectory(true, Path, Starts);
	TestTrue(TEXT("Trajectory splits at cut"), Starts.Num() == 2 && Starts[0] == 0 && Starts[1] == 2 &&
		Path.Num() == 3 && Path.Last().Equals(Pose.Location));
	TestEqual(TEXT("Scrubbing never evaluates source"), Camera->GetLastResult().Frame, int64(43));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraTakeReplayTest, "DreamCamera.Take.Replay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraTakeReplayTest::RunTest(const FString&)
{
	using namespace DreamCameraTakeTests;
	auto* Take = NewObject<UDreamCameraTake>();
	auto* Source = MakeObserver(true);
	auto* Good = MakeObserver(true);
	auto* WrongSweep = MakeObserver(true, 130.f);
	auto* WrongLens = MakeObserver(true, 100.f, 78.f);
	auto Hit = [](const FVector&, const FVector&, float) { return 80.f; };
	auto Input = Sample(9, 40.);
	Input.Scalars.Add(TEXT("Length"), 100.f);
	Input.Scalars.Add(TEXT("Lens"), 90.f);
	for (auto* Camera : {Source, Good, WrongSweep, WrongLens})
	{
		Camera->EvaluateWithSweep(Input, Hit);
	}
	// Only the second recorded frame uses the authored boom length and FOV.
	Input.Frame = 10;
	Input.Origin.X = 80.;
	Source->EvaluateWithSweep(Input, Hit);
	TestTrue(TEXT("Capture overridden shot"), Take->Capture(Source));
	Source->EvaluateWithSweep(Sample(11, 160.), Hit);
	TestTrue(TEXT("Capture authored shot"), Take->Capture(Source));
	FDreamCameraTakeFrame Frame;
	TestTrue(TEXT("Store individual sweeps"), Take->GetFrame(1, Frame) && Frame.Sweeps.Num() >= 2 &&
		Frame.Sweeps[0].Distance == 80.f && Frame.Result.bBlocked);

	FDreamCameraReplayReport Report;
	TestFalse(TEXT("Reject source as verifier"), Take->VerifyReplay(Source, Report));
	TestTrue(TEXT("Matching replay"), Take->VerifyReplay(Good, Report) && Report.MatchedFrames == 2 &&
		Report.FailedFrame == -1 && Report.Error.IsEmpty());
	TestTrue(TEXT("Success also restores state"), Good->GetLastContext().Frame == 9 && Take->VerifyReplay(Good, Report));
	TestTrue(TEXT("Different segment fails on second frame"), !Take->VerifyReplay(WrongSweep, Report) &&
		Report.MatchedFrames == 1 && Report.FailedFrame == 11 && !Report.Error.IsEmpty());
	TestTrue(TEXT("Matching sweeps but different pose"), !Take->VerifyReplay(WrongLens, Report) &&
		Report.MatchedFrames == 1 && Report.FailedFrame == 11 && Report.MaxAngleDegrees == 12.);
	for (auto* Camera : {Good, WrongSweep, WrongLens})
	{
		TestTrue(TEXT("Observer restored including history"), Camera->GetLastResult().Frame == 9 &&
			Camera->GetLastContext().Frame == 9 && Camera->GetLastSweeps().Num() >= 2 &&
			Camera->EvaluateWithSweep(Input, Hit).Gameplay.Pivot.Equals(FVector(60., 0., 0.)));
	}
	TestEqual(TEXT("Live observer remains at the end"), Source->GetLastResult().Frame, int64(11));
	return true;
}

#endif
