#include "DreamCameraBlend.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Curves/CurveFloat.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

#include <limits>

namespace DreamCameraBlendTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	FDreamCameraPose View(double X, double Yaw = 0.0)
	{
		FDreamCameraPose Result;
		Result.Location = FVector(X, 0.0, 0.0);
		Result.Pivot = FVector::ZeroVector;
		Result.Rotation = FRotator(0.0, Yaw, 0.0);
		Result.FieldOfView = 60.0f;
		Result.FocusDistance = 100.0f;
		return Result;
	}

	FDreamCameraTransition Transition(EDreamCameraBlend Mode)
	{
		FDreamCameraTransition Result;
		Result.Mode = Mode;
		Result.Duration = 1.0f;
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBlendPoseTest,
	"DreamCamera.Blend.PoseAndShortestArc", DreamCameraBlendTests::Flags)
bool FDreamCameraBlendPoseTest::RunTest(const FString&)
{
	using namespace DreamCameraBlendTests;
	FDreamCameraBlendState State;
	State.Reset(View(0.0, 170.0));
	State.Start(Transition(EDreamCameraBlend::Linear));
	FDreamCameraPose Target = View(100.0, -170.0);
	Target.Pivot.Y = 60.0;
	Target.FieldOfView = 90.0f;
	Target.FocusDistance = 300.0f;
	const FDreamCameraPose Mid = State.Step(Target, 0.5f);
	TestTrue(TEXT("Position and pivot"), Mid.Location.Equals(FVector(50, 0, 0)) && Mid.Pivot.Equals(FVector(0, 30, 0)));
	TestTrue(TEXT("Crosses the seam via 180"), FMath::Abs(FMath::Abs(Mid.Rotation.Yaw) - 180.0) < 0.001);
	TestEqual(TEXT("Lens"), Mid.FieldOfView, 75.0f);
	TestEqual(TEXT("Focus"), Mid.FocusDistance, 200.0f);
	Target.Location.X = 150.0;
	TestEqual(TEXT("Hits the current target"), State.Step(Target, 0.5f).Location.X, 150.0);
	TestFalse(TEXT("Finished"), State.IsActive());
	TestEqual(TEXT("Completion weight"), State.GetAlpha(), 1.0f);
	TestEqual(TEXT("Pass through"), State.Step(View(-2.0), 0.1f).Location.X, -2.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBlendCurvesTest,
	"DreamCamera.Blend.CurvesAndSnapshot", DreamCameraBlendTests::Flags)
bool FDreamCameraBlendCurvesTest::RunTest(const FString&)
{
	using namespace DreamCameraBlendTests;
	FDreamCameraBlendState State;
	State.Reset(View(0));
	FDreamCameraTransition Settings = Transition(EDreamCameraBlend::CubicBezier);
	// x(u) = u^2, y(u) = u. At t=1/4 the correct parameter is 1/2.
	Settings.ControlPoint1 = FVector2D(0.0, 1.0 / 3.0);
	Settings.ControlPoint2 = FVector2D(1.0 / 3.0, 2.0 / 3.0);
	State.Start(Settings);
	TestTrue(TEXT("Bezier uses the time handles"), FMath::Abs(State.Step(View(100), 0.25f).Location.X - 50.0) < 0.001);

	Settings = Transition(EDreamCameraBlend::Curve);
	Settings.Curve = NewObject<UCurveFloat>();
	Settings.Curve->FloatCurve.AddKey(0.0f, 2.0f);
	Settings.Curve->FloatCurve.AddKey(0.5f, 3.0f);
	Settings.Curve->FloatCurve.AddKey(1.0f, 6.0f);
	State.Reset(View(0));
	State.Start(Settings);
	State.Step(View(100), 0.125f);
	FDreamCameraBlendState Snapshot = State;
	Settings.Curve->FloatCurve.Reset();
	TestEqual(TEXT("Samples survive a curve edit"), State.Step(View(100), 0.375f).Location.X, 25.0);
	State.Reset(View(300));
	TestEqual(TEXT("Snapshot owns a full copy"), Snapshot.Step(View(100), 0.375f).Location.X, 25.0);
	State.Reset(View(0));
	State.Start(Settings);
	TestEqual(TEXT("Degenerate curve falls back to smooth"), State.Step(View(100), 0.25f).Location.X, 15.625);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBlendOrbitTest,
	"DreamCamera.Blend.OrbitAndPoles", DreamCameraBlendTests::Flags)
bool FDreamCameraBlendOrbitTest::RunTest(const FString&)
{
	using namespace DreamCameraBlendTests;
	FDreamCameraBlendState State;
	State.Reset(View(100));
	State.Start(Transition(EDreamCameraBlend::Orbit));
	FDreamCameraPose Target = View(-180);
	Target.Pivot.X = 20.0;
	const FDreamCameraPose Mid = State.Step(Target, 0.5f);
	TestTrue(TEXT("Opposite directions orbit the moving center"), Mid.Location.Equals(FVector(10, 150, 0), 0.001));
	State.Reset(View(0));
	State.Start(Transition(EDreamCameraBlend::Orbit));
	TestTrue(TEXT("Zero radius has a finite linear fallback"), State.Step(Target, 0.5f).Location.Equals(FVector(-90, 0, 0)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraFramedOrbitTest,
	"DreamCamera.Blend.FramedOrbit", DreamCameraBlendTests::Flags)

bool FDreamCameraFramedOrbitTest::RunTest(const FString&)
{
	using namespace DreamCameraBlendTests;
	const FVector Bearing = FVector(-1., .15, .04).GetSafeNormal();
	auto Shot = [Bearing](double Radius, double Pitch, double Yaw, const FVector& Pivot)
	{
		FDreamCameraPose Pose;
		Pose.Pivot = Pivot;
		Pose.Rotation = FRotator(Pitch, Yaw, 0.);
		Pose.Location = Pose.Pivot + Pose.Rotation.RotateVector(Bearing * Radius);
		return Pose;
	};
	auto Settings = Transition(EDreamCameraBlend::Orbit);
	Settings.bFramePivot = true;
	const auto Start = Shot(210., -10., 163., FVector(1., 2., 3.));
	for (const int Hz : {30, 60, 120})
	{
		FDreamCameraBlendState State;
		State.Reset(Start);
		State.Start(Settings);
		for (int32 I = 1; I <= Hz; ++I)
		{
			const auto Target = Shot(1200., -72., -136., FVector(300. * I / Hz, 24., 85.));
			const auto P = State.Step(Target, 1.f / Hz);
			const FVector Local = P.Rotation.UnrotateVector(P.Location - P.Pivot);
			TestTrue(TEXT("Keep the authored bearing"), Local.GetSafeNormal().Equals(Bearing, 1.e-6));
			TestTrue(TEXT("Keep the horizon level"), FMath::Abs(P.Rotation.Roll) < 1.e-5);
			TestTrue(TEXT("Keep the expected zoom"), FMath::Abs(Local.Size() - (210. + 990. * State.GetAlpha())) < .001);
			if (I == Hz) TestTrue(TEXT("End on the live shot"), P.Location.Equals(Target.Location, .001));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBlendInterruptTest,
	"DreamCamera.Blend.InterruptionAndVelocity", DreamCameraBlendTests::Flags)
bool FDreamCameraBlendInterruptTest::RunTest(const FString&)
{
	using namespace DreamCameraBlendTests;
	FDreamCameraBlendState State;
	State.Reset(View(0));
	State.Start(Transition(EDreamCameraBlend::Linear));
	const FDreamCameraPose Last = State.Step(View(100), 0.5f);
	State.Start(Transition(EDreamCameraBlend::Smooth));
	const FDreamCameraPose Reversal = View(-100);
	TestEqual(TEXT("No discontinuity at interruption"), State.Step(Reversal, 0.0f).Location.X, Last.Location.X);
	const double Speed = (State.Step(Reversal, 0.0001f).Location.X - Last.Location.X) / 0.0001;
	TestTrue(TEXT("Outgoing speed survives a reversal"), FMath::Abs(Speed - 100.0) < 0.2);

	State.Reset(View(0, 179));
	FDreamCameraPose Moving = View(10, -179);
	Moving.Pivot.Y = 5.0;
	Moving.FieldOfView = 62.0f;
	Moving.FocusDistance = 110.0f;
	State.Step(Moving, 0.1f);
	State.Start(Transition(EDreamCameraBlend::Inertial));
	const FDreamCameraPose Next = State.Step(View(-10, -179), 0.001f);
	TestTrue(TEXT("Idle tracking supplies velocity"), FMath::Abs(Next.Location.X - 10.1) < 0.001);
	TestTrue(TEXT("Pivot and lens carry"), Next.Pivot.Y > 5.04 && Next.FieldOfView > 62.01f && Next.FocusDistance > 110.09f);
	TestTrue(TEXT("Angular velocity uses the short arc"), FMath::Abs(Next.Rotation.Yaw + 178.98) < 0.001);

	FDreamCameraTransition Settings = Transition(EDreamCameraBlend::Linear);
	Settings.bPreserveVelocity = false;
	State.Start(Settings);
	TestTrue(TEXT("Opt out gives literal interpolation"), FMath::Abs(State.Step(View(0), 0.125f).Location.X - Next.Location.X * 0.875) < 0.001);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBlendRateTest,
	"DreamCamera.Blend.FrameRateAndHitches", DreamCameraBlendTests::Flags)
bool FDreamCameraBlendRateTest::RunTest(const FString&)
{
	using namespace DreamCameraBlendTests;
	auto Simulate = [](int32 Rate)
	{
		FDreamCameraBlendState State;
		State.Reset(View(0));
		State.Start(Transition(EDreamCameraBlend::Smooth));
		const float Delta = 1.0f / Rate;
		for (int32 Frame = 1; Frame <= Rate / 2; ++Frame)
		{
			const double Time = double(Frame) / Rate;
			State.Step(View(100.0 + 30.0 * Time, 120.0 * Time), Delta);
		}
		State.Start(Transition(EDreamCameraBlend::Spring));
		FDreamCameraPose Result;
		for (int32 Frame = 1; Frame <= Rate / 5; ++Frame)
		{
			Result = State.Step(View(-50, -80), Delta);
		}
		return Result;
	};
	const FDreamCameraPose A = Simulate(30);
	const FDreamCameraPose B = Simulate(120);
	TestTrue(TEXT("Interruption from a moving target agrees at 30 and 120 Hz"),
		A.Location.Equals(B.Location, 0.001) && A.Rotation.Equals(B.Rotation, 0.001));

	FDreamCameraBlendState State;
	State.Reset(View(0));
	State.Start(Transition(EDreamCameraBlend::Spring));
	TestEqual(TEXT("Hitch settles directly"), State.Step(View(100), 3.0f).Location.X, 100.0);
	State.Start(Transition(EDreamCameraBlend::Inertial));
	TestTrue(TEXT("No residual hitch velocity"), State.Step(View(100), 0.01f).Location.Equals(FVector(100, 0, 0)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraBlendInvalidTest,
	"DreamCamera.Blend.InvalidInputAndCuts", DreamCameraBlendTests::Flags)
bool FDreamCameraBlendInvalidTest::RunTest(const FString&)
{
	using namespace DreamCameraBlendTests;
	const float Invalid = std::numeric_limits<float>::quiet_NaN();
	FDreamCameraBlendState State;
	State.Reset(View(1));
	FDreamCameraTransition Settings = Transition(EDreamCameraBlend::Spring);
	Settings.SpringResponse = Invalid;
	State.Start(Settings);
	TestEqual(TEXT("Invalid delta holds"), State.Step(View(100), Invalid).Location.X, 1.0);
	TestEqual(TEXT("Negative delta holds"), State.Step(View(100), -1.0f).Location.X, 1.0);
	FDreamCameraPose Bad = View(100);
	Bad.Location.X = Invalid;
	Bad.Pivot.Z = Invalid;
	Bad.Rotation.Yaw = Invalid;
	Bad.FieldOfView = Invalid;
	Bad.FocusDistance = Invalid;
	TestTrue(TEXT("Malformed target cannot poison state"), State.Step(Bad, 0.25f).IsFinite());
	Settings.Duration = Invalid;
	State.Start(Settings);
	TestFalse(TEXT("Invalid duration cuts"), State.IsActive());
	TestEqual(TEXT("Cut follows target immediately"), State.Step(View(900), 0.0f).Location.X, 900.0);
	State.Start(Transition(EDreamCameraBlend::Linear));
	TestEqual(TEXT("Cuts clear velocity"), State.Step(View(0), 0.125f).Location.X, 787.5);
	return true;
}

#endif
