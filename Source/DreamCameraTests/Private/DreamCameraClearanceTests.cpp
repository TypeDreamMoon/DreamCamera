#include "DreamCameraClearance.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraClearanceFreeZoom, "DreamCamera.Clearance.AuthoredZoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraClearanceFreeZoom::RunTest(const FString&)
{
	FDreamCameraCollisionSettings Settings;
	Settings.bPredict = false;
	FDreamCameraClearanceState State;
	auto Step = [&](double Length, float Hit = -1.f)
	{
		return State.Solve(FVector::ZeroVector, FVector(-Length,0.,0.), FVector::ZeroVector,
			1.f/60.f, false, Settings, [Hit](const FVector&,const FVector&,float){ return Hit; });
	};
	Step(210.);
	TestTrue(TEXT("Compatibility mode limits arm extension"), Step(800.).Distance < 216.);
	State.Reset();
	Settings.bFollowFreeZoom = true;
	Step(210.);
	TestEqual(TEXT("Open zoom follows the rig"), Step(1200.).Distance, 1200.f);
	TestEqual(TEXT("Immediate reframe inward"), Step(210.).Distance, 210.f);
	const auto Wall = Step(1200., 131.25f);
	TestTrue(TEXT("Never skip a present hit"), Wall.bBlocked && Wall.Distance == 130.f);
	TestTrue(TEXT("Leaving a wall still requires recovery"), Step(1200.).Distance < 136.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraClearanceHighRate, "DreamCamera.Clearance.HighFrameRate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraClearanceHighRate::RunTest(const FString& Parameters)
{
	const FDreamCameraCollisionSettings Settings;
	for (const int32 Hz : {60, 120, 240, 480})
	{
		FDreamCameraClearanceState State;
		int32 Queries = 0;
		auto Wall = [&Queries](const FVector& Start, const FVector&, float Radius)
		{
			++Queries;
			return Start.Y > 30. ? 113.25f - Radius : -1.f;
		};
		const float Dt = 1.f / Hz;
		const FVector Velocity(0., 600., 0.);
		FDreamCameraClearanceResult Result;
		for (int32 Frame = 0; Frame <= Hz / 20; ++Frame)
		{
			const FVector Pivot(0., 600. * Frame / Hz, 0.);
			Result = State.Solve(Pivot, Pivot + FVector(300., 0., 0.), Velocity, Dt, false, Settings, Wall);
		}

		TestEqual(TEXT("First sample uses only the present ray"), Queries, 1 + 4 * (Hz / 20));
		TestFalse(TEXT("Prediction alone does not report contact"), Result.bBlocked);
		TestEqual(TEXT("Actual line of sight remains open"), Result.Clear, 300.f);
		TestEqual(TEXT("Nearest horizon discounts a 200 cm obstruction"), Result.Limit, 117.41824f, 0.001f);
		TestEqual(TEXT("50 ms of retraction at every sample rate"), Result.Distance, 249.f, 0.001f);

		Result = State.Solve(FVector(0., 31., 0.), FVector(300., 31., 0.), Velocity, Dt, false, Settings, Wall);
		TestTrue(TEXT("Actual contact overrides the rate limit"), Result.bBlocked);
		TestEqual(TEXT("Radius and padding are each applied once"), Result.Distance, 100.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraClearanceColonnade, "DreamCamera.Clearance.Colonnade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraClearanceColonnade::RunTest(const FString& Parameters)
{
	FDreamCameraCollisionSettings Settings;
	Settings.bPredict = false;
	FDreamCameraClearanceState State;
	const FVector Across(0., 500., 0.);
	const FVector Along(500., 0., 0.);
	int32 Queries = 0;
	auto Step = [&](FDreamCameraClearanceState& Camera, const FVector& Velocity, bool bPillar)
	{
		return Camera.Solve(FVector::ZeroVector, FVector(300., 0., 0.), Velocity, 1.f / 120.f,
			false, Settings, [&](const FVector&, const FVector&, float)
			{
				++Queries;
				return bPillar ? 101.25f : -1.f;
			});
	};
	Step(State, Across, false);
	FDreamCameraClearanceState Longitudinal = State;
	Step(Longitudinal, Along, true);
	Step(State, Across, true);
	for (int32 Frame = 0; Frame < 36; ++Frame)
	{
		Step(State, Across, false);
		Step(Longitudinal, Along, false);
	}
	TestEqual(TEXT("Bridge a 300 ms gap during lateral travel"), State.GetDistance(), 100.f);
	TestTrue(TEXT("Longitudinal motion recovers sooner"), Longitudinal.GetDistance() > 100.f);
	TestEqual(TEXT("Disabled prediction uses one sweep per frame"), Queries, 75);

	Step(State, Across, true);
	FDreamCameraClearanceState Checkpoint = State;
	for (int32 Frame = 0; Frame < 36; ++Frame)
	{
		Step(State, Across, false);
	}
	TestEqual(TEXT("Equal depth contact renews the hold"), State.GetDistance(), 100.f);
	for (int32 Frame = 0; Frame < 30; ++Frame)
	{
		Step(State, Across, false);
	}
	TestTrue(TEXT("A long gap allows a controlled return"), State.GetDistance() > 100.f && State.GetDistance() < 130.f);
	for (int32 Frame = 0; Frame < 66; ++Frame)
	{
		Step(Checkpoint, Across, false);
	}
	TestEqual(TEXT("A restored checkpoint includes the pending delay"), Checkpoint.GetDistance(), State.GetDistance());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraClearanceCorner, "DreamCamera.Clearance.Corner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraClearanceCorner::RunTest(const FString& Parameters)
{
	FDreamCameraClearanceState State;
	FDreamCameraCollisionSettings Settings;
	const FVector Origin = FVector::ZeroVector;
	auto Plane = [](const FVector& Start, const FVector& End, float Radius)
	{
		const double TravelY = 60. - Start.Y - Radius;
		return End.Y - Start.Y <= TravelY ? -1.f :
			static_cast<float>(FVector::Distance(Start, End) * TravelY / (End.Y - Start.Y));
	};
	State.Solve(Origin, FVector(300., 0., 0.), Origin, 0.01f, false, Settings, Plane);
	auto Result = State.Solve(Origin, FVector(300., 40., 0.), Origin, 0.01f, false, Settings, Plane);
	TestTrue(TEXT("A stationary pivot can predict an orbit collision"), Result.Limit < Result.Distance && !Result.bBlocked);
	TestEqual(TEXT("Only the forecast is rate limited"), Result.Distance, 289.8f);
	Result = State.Solve(Origin, FVector(0., 300., 0.), Origin, 0.01f, false, Settings, Plane);
	TestTrue(TEXT("The current segment intersects the wall"), Result.bBlocked);
	TestEqual(TEXT("The camera stays on the new ray through the turn"), Result.Location, FVector(0., 46.75, 0.));

	Settings.Radius = 5.f;
	Settings.Padding = 2.f;
	Result = State.Solve(Origin, FVector(0., 300., 0.), Origin, 0.01f, true, Settings, Plane);
	TestEqual(TEXT("Custom probe settings apply even on a cut"), Result.Distance, 53.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraClearanceContinuity, "DreamCamera.Clearance.ResetAndOverlap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraClearanceContinuity::RunTest(const FString& Parameters)
{
	const FDreamCameraCollisionSettings Settings;
	FDreamCameraClearanceState State;
	const FVector Pivot(25., -30., 42.);
	const FVector Offset(300., 0., 0.);
	int32 Count = 0;
	float Hit = 101.25f;
	auto Probe = [&](const FVector&, const FVector&, float)
	{
		++Count;
		return Hit;
	};
	auto Step = [&](FVector Start, float Dt, bool bCut = false)
	{
		return State.Solve(Start, Start + Offset, FVector::ZeroVector, Dt, bCut, Settings, Probe);
	};

	Step(Pivot, 0.01f);
	Hit = -1.f;
	TestEqual(TEXT("Explicit cut discards previous compression"), Step(Pivot, 0.01f, true).Distance, 300.f);
	Hit = 101.25f;
	Step(Pivot, 0.01f);
	Hit = -1.f;
	TestEqual(TEXT("A hitch discards old timing"), Step(Pivot, 0.16f).Distance, 300.f);
	Hit = 101.25f;
	Step(Pivot, 0.01f);
	Hit = -1.f;
	TestEqual(TEXT("Teleport skips prediction"), Step(Pivot + Offset, 0.01f).Distance, 300.f);
	TestEqual(TEXT("No look-ahead across discontinuities"), Count, 6);

	Hit = 0.f;
	const auto Overlap = Step(Pivot + Offset, 0.f);
	TestEqual(TEXT("An initial overlap collapses to the pivot even on pause"), Overlap.Location, Pivot + Offset);
	TestTrue(TEXT("Initial overlap is reported"), Overlap.bBlocked && Overlap.Distance == 0.f);
	Hit = -1.f;
	TestEqual(TEXT("A clear pivot restores a collapsed camera"), Step(Pivot + Offset, 0.01f).Distance, 300.f);

	State.Reset();
	TestEqual(TEXT("Reset clears the last distance"), State.GetDistance(), 0.f);
	const int32 Before = Count;
	TestEqual(TEXT("Cold start after reset"), Step(Pivot, 0.01f).Distance, 300.f);
	const auto Zero = State.Solve(Pivot, Pivot, FVector::ZeroVector, 0.01f, false, Settings, Probe);
	TestEqual(TEXT("A zero length ray is already at its destination"), Zero.Location, Pivot);
	TestEqual(TEXT("No stale prediction or degenerate sweep"), Count, Before + 1);
	return true;
}

#endif
