#include "DreamCameraNodes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraRigNodesTest, "DreamCamera.Nodes.Rig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraRigNodesTest::RunTest(const FString&)
{
	FDreamCameraContext Input;
	Input.Origin = FVector(100., 200., 30.);
	Input.bHasTarget = true;
	Input.Target = FVector(800., 200., 20.);
	Input.ControlRotation = FRotator(0., 90., 0.);
	FDreamCameraPose View;
	auto* Pivot = NewObject<UDreamCameraPivotNode>();
	Pivot->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("First-person eye"), View.Location.Equals(FVector(100., 200., 110.)));
	TestTrue(TEXT("Control forward"), View.Rotation.Vector().Equals(FVector::RightVector));

	auto* Boom = NewObject<UDreamCameraBoomNode>();
	Boom->SocketOffset.Y = 20.;
	Boom->LengthScalar = TEXT("Zoom");
	Boom->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Fallback length and shoulder"), View.Location.Equals(FVector(80., -100., 110.)));
	Input.Scalars.Add(Boom->LengthScalar, 50.f);
	Boom->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Rebuild from pivot"), View.Location.Equals(FVector(80., 150., 110.)));

	auto* Offset = NewObject<UDreamCameraOffsetNode>();
	Offset->Offset = FVector(10., 0., 0.);
	Offset->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Local offset"), View.Location.Equals(FVector(80., 160., 110.)));
	TestTrue(TEXT("Unmoved pivot"), View.Pivot.Equals(FVector(100., 200., 110.)));
	Offset->bLocalSpace = false;
	Offset->bMovePivot = true;
	Offset->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("World offset"), View.Pivot.Equals(FVector(110., 200., 110.)));

	Pivot->RotationSource = EDreamCameraRotationSource::Fixed;
	Pivot->RotationOffset = FRotator(-90., 0., 0.);
	Pivot->Evaluate_Implementation(Input, View);
	Boom->SocketOffset = FVector::ZeroVector;
	Boom->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Top-down eye"), View.Location.Equals(FVector(100., 200., 160.)));
	Pivot->bUseTarget = true;
	Pivot->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Target-relative pivot"), View.Pivot.Equals(Input.Target + Pivot->Offset));
	Input.bHasTarget = false;
	Pivot->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Falls back to subject"), View.Pivot.Equals(Input.Origin + Pivot->Offset));

	auto* Lens = NewObject<UDreamCameraFOVNode>();
	Lens->FOVScalar = TEXT("FOV");
	Input.Scalars.Add(Lens->FOVScalar, 200.f);
	Lens->Evaluate_Implementation(Input, View);
	TestEqual(TEXT("Projectable FOV"), View.FieldOfView, 175.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraLookAtTest, "DreamCamera.Nodes.Composition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraLookAtTest::RunTest(const FString&)
{
	auto* Aim = NewObject<UDreamCameraLookAtNode>();
	Aim->bSetFocusDistance = true;
	Aim->ScreenPoint = FVector2D(0.75, 0.25);
	FDreamCameraContext Input;
	Input.bHasTarget = true;
	Input.Up = FVector::UpVector;
	Input.Target = FVector(-300., 20., 100.);
	for (float Aspect : {0.5f, 1.f, 16.f / 9.f, 3.f})
	{
		Input.AspectRatio = Aspect;
		FDreamCameraPose View;
		View.Location = FVector::ZeroVector;
		View.Rotation = FRotator::ZeroRotator;
		View.FieldOfView = 90.f;
		Aim->Evaluate_Implementation(Input, View);
		const FVector Local = View.Rotation.UnrotateVector(Input.Target);
		TestTrue(TEXT("Acquires a target behind the eye"), Local.X > 0.);
		TestTrue(TEXT("Horizontal projection"), FMath::Abs(Local.Y - 0.5 * Local.X) < 0.001);
		TestTrue(TEXT("Vertical projection"), FMath::Abs(Local.Z * Aspect - 0.5 * Local.X) < 0.001);
		TestTrue(TEXT("Focus along optical axis"), FMath::Abs(View.FocusDistance - Local.X) < 0.001);
	}

	FDreamCameraPose View;
	View.Location = FVector::ZeroVector;
	View.Rotation = FRotator::ZeroRotator;
	View.FieldOfView = 90.f;
	Aim->ScreenPoint = FVector2D(0.5, 0.5);
	Aim->DeadZone = FVector2D(0.1, 0.1);
	Input.Target = FVector(100., 15., 0.);
	Aim->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Inside box keeps orientation"), View.Rotation.IsNearlyZero());
	Input.Target.Y = 100.;
	Aim->Evaluate_Implementation(Input, View);
	const FVector Edge = View.Rotation.UnrotateVector(Input.Target);
	TestTrue(TEXT("Stops at the nearest edge"), FMath::Abs(Edge.Y - 0.2 * Edge.X) < 0.001);
	const FRotator Held = View.Rotation;
	Input.Target = View.Location;
	Aim->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Coincident target holds"), View.Rotation.Equals(Held));
	Input.bHasTarget = false;
	Input.Target = FVector::UpVector;
	Aim->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("No target holds"), View.Rotation.Equals(Held));
	Input.bHasTarget = true;
	Aim->DeadZone = FVector2D::ZeroVector;
	Aim->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Pole remains finite"), View.Rotation.Vector().Equals(FVector::UpVector));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraDampingTest, "DreamCamera.Nodes.Damping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraDampingTest::RunTest(const FString&)
{
	auto* Filter = NewObject<UDreamCameraDampingNode>();
	Filter->PositionHalfLife = Filter->RotationHalfLife = Filter->FOVHalfLife = 0.1f;
	FDreamCameraContext Input;
	Input.bCut = false;
	Input.DeltaSeconds = 0.1f;
	FDreamCameraPose Start;
	Start.Pivot = Start.Location = FVector::ZeroVector;
	Start.Rotation = FRotator(0., 170., 0.);
	Start.FieldOfView = 60.f;
	Filter->Evaluate_Implementation(Input, Start);

	FDreamCameraPose End;
	End.Pivot = End.Location = FVector(100., 0., 0.);
	End.Rotation = FRotator(0., -170., 0.);
	End.FieldOfView = 100.f;
	FDreamCameraPose OneStep = End;
	Filter->Evaluate_Implementation(Input, OneStep);
	TestTrue(TEXT("One half-life"), OneStep.Location.Equals(FVector(50., 0., 0.)));
	TestTrue(TEXT("Damped pivot"), OneStep.Pivot.Equals(OneStep.Location));
	TestTrue(TEXT("Quaternion shortest path"), OneStep.Rotation.Vector().Equals(-FVector::ForwardVector));
	TestEqual(TEXT("Lens midpoint"), OneStep.FieldOfView, 80.f);
	auto* Copy = DuplicateObject(Filter, GetTransientPackage());
	FDreamCameraPose Preview = End;
	Copy->Evaluate(Input, Preview);
	TestTrue(TEXT("Checkpoint continues damping"), Preview.Location.Equals(FVector(75., 0., 0.)));
	FDreamCameraPose Live = End;
	Filter->Evaluate(Input, Live);
	TestTrue(TEXT("Preview leaves live history alone"), Live.Location.Equals(Preview.Location));

	Filter->ResetState_Implementation();
	Filter->Evaluate_Implementation(Input, Start);
	Input.DeltaSeconds = 0.05f;
	FDreamCameraPose Half = End;
	Filter->Evaluate_Implementation(Input, Half);
	Half = End;
	Filter->Evaluate_Implementation(Input, Half);
	TestTrue(TEXT("Subdivision position"), Half.Location.Equals(OneStep.Location, 0.001));
	TestTrue(TEXT("Subdivision rotation"), Half.Rotation.Equals(OneStep.Rotation, 0.001));

	Input.DeltaSeconds = 0.f;
	Filter->bDampPivot = false;
	FDreamCameraPose Paused = End;
	Filter->Evaluate_Implementation(Input, Paused);
	TestTrue(TEXT("Paused location"), Paused.Location.Equals(Half.Location));
	TestTrue(TEXT("Independent pivot"), Paused.Pivot.Equals(End.Pivot));
	Input.bCut = true;
	FDreamCameraPose Cut = End;
	Filter->Evaluate_Implementation(Input, Cut);
	TestTrue(TEXT("Cut snaps"), Cut.Location.Equals(End.Location) && Cut.Rotation.Equals(End.Rotation));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraMotionNodesTest, "DreamCamera.Nodes.Motion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraMotionNodesTest::RunTest(const FString&)
{
	FDreamCameraContext Input;
	Input.Up = FVector::RightVector;
	Input.Velocity = FVector(100., 800., 0.);
	Input.Acceleration = FVector(0., 0., 200.);
	FDreamCameraPose View;
	View.Location = View.Pivot = FVector::ZeroVector;
	View.Rotation = FRotator::ZeroRotator;
	View.FieldOfView = 80.f;
	auto* Lead = NewObject<UDreamCameraVelocityLeadNode>();
	Lead->LeadSeconds = 1.f;
	Lead->MaxDistance = 10.f;
	Lead->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Bounded planar prediction"), View.Location.Equals(FVector(10., 0., 0.)));
	Lead->bUseAcceleration = true;
	Lead->MaxDistance = 200.f;
	Lead->Evaluate_Implementation(Input, View);
	TestTrue(TEXT("Acceleration prediction"), View.Pivot.Equals(FVector(110., 0., 100.)));
	TestTrue(TEXT("Offset preserved"), View.Pivot.Equals(View.Location));

	auto* Response = NewObject<UDreamCameraSpeedResponseNode>();
	Response->Evaluate_Implementation(Input, View);
	TestEqual(TEXT("Empty curve ignored"), View.FieldOfView, 80.f);
	Response->FOVDelta.GetRichCurve()->AddKey(0.f, 0.f);
	Response->FOVDelta.GetRichCurve()->AddKey(200.f, 10.f);
	Response->Pullback.GetRichCurve()->AddKey(100.f, 25.f);
	Response->Evaluate_Implementation(Input, View);
	TestEqual(TEXT("Planar speed sampled"), View.FieldOfView, 85.f);
	TestTrue(TEXT("Local dolly"), View.Location.Equals(FVector(85., 0., 100.)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraRecenterTest, "DreamCamera.Nodes.Recenter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraRecenterTest::RunTest(const FString&)
{
	auto* Turn = NewObject<UDreamCameraRecenterNode>();
	Turn->HalfLife = 0.f;
	Turn->MaxDegreesPerSecond = 100.f;
	Turn->StrengthScalar = TEXT("Assist");
	FDreamCameraContext Input;
	Input.bCut = false;
	Input.bManualLook = false;
	Input.InputIdleSeconds = 0.f;
	Input.DeltaSeconds = 0.1f;
	Input.Up = FVector::UpVector;
	Input.Facing = FRotator(0., 90., 0.);
	Input.ControlRotation = FRotator(-15., 0., 0.);
	FDreamCameraPose View;
	const auto Tick = [&]()
	{
		View.Rotation = Input.ControlRotation;
		Turn->Evaluate_Implementation(Input, View);
		return View.Rotation.Yaw;
	};
	TestTrue(TEXT("Delay"), FMath::IsNearlyZero(Tick()));
	Input.InputIdleSeconds = 1.f;
	TestTrue(TEXT("Bounded rate"), FMath::IsNearlyEqual(Tick(), 10., 0.001));
	auto* Copy = DuplicateObject(Turn, GetTransientPackage());
	FDreamCameraPose Preview;
	Preview.Rotation = Input.ControlRotation;
	Copy->Evaluate(Input, Preview);
	TestTrue(TEXT("Checkpoint continues turn"), FMath::IsNearlyEqual(Preview.Rotation.Yaw, 20., 0.001));
	TestTrue(TEXT("Accumulates on fresh input"), FMath::IsNearlyEqual(Tick(), 20., 0.001));
	TestTrue(TEXT("Preserves pitch"), FMath::IsNearlyEqual(View.Rotation.Pitch, -15., 0.001));
	Input.bManualLook = true;
	TestTrue(TEXT("Manual wins"), FMath::IsNearlyZero(Tick()));
	Input.bManualLook = false;
	Input.Scalars.Add(Turn->StrengthScalar, 0.f);
	TestTrue(TEXT("User disabled"), FMath::IsNearlyZero(Tick()));
	Input.Scalars.Add(Turn->StrengthScalar, 1.f);
	Turn->bUseVelocity = true;
	Input.Velocity = FVector(0., -200., 0.);
	TestTrue(TEXT("Velocity reference"), FMath::IsNearlyEqual(Tick(), -10., 0.001));
	Input.bCut = true;
	TestTrue(TEXT("Cut clears offset"), FMath::IsNearlyZero(Tick()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraNoiseTest, "DreamCamera.Nodes.Noise",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraNoiseTest::RunTest(const FString&)
{
	auto* Noise = NewObject<UDreamCameraNoiseNode>();
	Noise->TranslationAmplitude = FVector(2., 2., 2.);
	Noise->AmplitudeScalar = TEXT("Impact");
	FDreamCameraContext Input;
	Input.bCut = false;
	Input.DeltaSeconds = 1.f / 60.f;
	const FDreamCameraPose Base;
	FDreamCameraPose First = Base;
	Noise->Evaluate_Implementation(Input, First);
	TestFalse(TEXT("Nonzero displacement"), First.Location.Equals(Base.Location));
	auto* Copy = DuplicateObject(Noise, GetTransientPackage());
	FDreamCameraPose Preview = Base;
	Copy->Evaluate(Input, Preview);
	FDreamCameraPose Second = Base;
	Noise->Evaluate_Implementation(Input, Second);
	TestTrue(TEXT("Checkpoint continues phase"), Preview.Location.Equals(Second.Location));
	TestFalse(TEXT("Advancing phase"), Second.Location.Equals(First.Location));
	Input.bCut = true;
	FDreamCameraPose Repeat = Base;
	Noise->Evaluate_Implementation(Input, Repeat);
	TestTrue(TEXT("Repeat after cut"), Repeat.Location.Equals(First.Location) && Repeat.Rotation.Equals(First.Rotation));
	Input.Scalars.Add(Noise->AmplitudeScalar, 0.f);
	FDreamCameraPose Muted = Base;
	Noise->Evaluate_Implementation(Input, Muted);
	TestTrue(TEXT("Envelope disabled"), Muted.Location.Equals(Base.Location) && Muted.Rotation.Equals(Base.Rotation));
	return true;
}

#endif
