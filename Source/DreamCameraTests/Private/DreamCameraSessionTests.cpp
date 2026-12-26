#include "DreamCameraSessionTests.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DreamCameraComponent.h"
#include "DreamCameraNodes.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

namespace DreamCameraSessionTests
{
	static constexpr float Step = 1.f / 16.f;

	static FDreamCameraContext Sample(int64 Frame, double X = 0.)
	{
		FDreamCameraContext Context;
		Context.Frame = Frame;
		Context.DeltaSeconds = Step;
		Context.Origin.X = X;
		return Context;
	}

	static UDreamCameraRig* AddRig(UDreamCameraAsset* Asset, FName Name)
	{
		auto* Rig = NewObject<UDreamCameraRig>(Asset);
		Rig->Name = Name;
		Rig->Enter.Duration = 0.f;
		Asset->Rigs.Add(Rig);
		return Rig;
	}

	template <typename T>
	static T* AddNode(UDreamCameraRig* Rig)
	{
		auto* Node = NewObject<T>(Rig);
		Rig->Nodes.Add(Node);
		return Node;
	}

	static UDreamCameraAsset* MakeAsset()
	{
		auto* Asset = NewObject<UDreamCameraAsset>();
		Asset->bCollision = false;
		Asset->DefaultRig = TEXT("Follow");
		auto* Follow = AddRig(Asset, Asset->DefaultRig);
		AddNode<UDreamCameraPivotNode>(Follow)->Offset = FVector::ZeroVector;
		return Asset;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraSessionTimeTest, "DreamCamera.Session.Time",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraSessionTimeTest::RunTest(const FString&)
{
	using namespace DreamCameraSessionTests;
	auto* Asset = MakeAsset();
	AddNode<UDreamCameraDampingNode>(Asset->FindRig(Asset->DefaultRig))->PositionHalfLife = Step;
	auto* A = NewObject<UDreamCameraComponent>();
	auto* B = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Shared asset installed"), A->SetCameraAsset(Asset) && B->SetCameraAsset(Asset)))
	{
		return false;
	}
	auto Check = [&](const TCHAR* What, const FDreamCameraResult& Result, int64 Frame, double X)
	{
		TestTrue(What, Result.bValid && Result.Frame == Frame &&
			Result.Gameplay.Location.Equals(FVector(X, 0., 0.), 0.001));
	};
	Check(TEXT("First observer"), A->EvaluateCamera(Sample(10)), 10, 0.);
	Check(TEXT("Second observer"), B->EvaluateCamera(Sample(10, 800.)), 10, 800.);
	Check(TEXT("One half-life"), A->EvaluateCamera(Sample(11, 80.)), 11, 40.);
	Check(TEXT("Duplicate frame"), A->EvaluateCamera(Sample(11, 80.)), 11, 40.);
	Check(TEXT("Separate damping history"), B->EvaluateCamera(Sample(11, 400.)), 11, 600.);

	auto Invalid = Sample(12, 800.);
	Invalid.DeltaSeconds = -Step;
	TestFalse(TEXT("Negative dt rejected"), A->EvaluateCamera(Invalid).bValid);
	TestFalse(TEXT("Negative frame rejected"), A->EvaluateCamera(Sample(-1)).bValid);
	TestFalse(TEXT("Older frame rejected"), A->EvaluateCamera(Sample(10, 500.)).bValid);
	Check(TEXT("Invalid samples leave last result intact"), A->GetLastResult(), 11, 40.);
	Check(TEXT("Preview uses live history"), A->PreviewCamera(Sample(15, 200.)), 15, 120.);
	Check(TEXT("Preview leaves frame unchanged"), A->GetLastResult(), 11, 40.);
	Check(TEXT("Preview never advanced damping"), A->EvaluateCamera(Sample(12, 80.)), 12, 60.);
	auto Cut = Sample(13, 500.);
	Cut.bCut = true;
	Check(TEXT("Cut discards damping"), A->EvaluateCamera(Cut), 13, 500.);
	A->ResetCamera();
	TestFalse(TEXT("Reset clears cached result"), A->GetLastResult().bValid);
	Check(TEXT("Reset restarts clock and damping"), A->EvaluateCamera(Sample(0, 50.)), 0, 50.);
	Check(TEXT("Reset affects one observer"), B->EvaluateCamera(Sample(12, 400.)), 12, 500.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraSessionSnapshotTest, "DreamCamera.Session.Snapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraSessionSnapshotTest::RunTest(const FString&)
{
	using namespace DreamCameraSessionTests;
	auto* Asset = MakeAsset();
	auto* Shot = AddRig(Asset, TEXT("Survey"));
	Shot->Enter.Duration = 4.f * Step;
	Shot->Enter.Mode = EDreamCameraBlend::Linear;
	Shot->Enter.bPreserveVelocity = false;
	AddNode<UDreamCameraPivotNode>(Shot)->Offset = FVector(0., 0., 100.);
	AddNode<UDreamCameraDampingNode>(Shot)->PositionHalfLife = Step;
	auto* Visual = AddRig(Asset, TEXT("Shake"));
	Asset->VisualRig = Visual->Name;
	AddNode<UDreamCameraNoiseNode>(Visual)->TranslationAmplitude = FVector(1., 2., 3.);

	auto* Camera = NewObject<UDreamCameraComponent>();
	auto* Other = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install observers"), Camera->SetCameraAsset(Asset) && Other->SetCameraAsset(Asset)))
	{
		return false;
	}
	Camera->EvaluateCamera(Sample(1));
	const auto Request = Camera->RequestRig(Camera, Shot->Name);
	const auto Start = Camera->EvaluateCamera(Sample(2, 40.));
	TestTrue(TEXT("Snapshot during live transition"), Request.IsValid() && Start.bValid &&
		Start.MainRig == Shot->Name && Start.BlendAlpha > 0.f && Start.BlendAlpha < 1.f);
	auto* Bookmark = Camera->CaptureSnapshot();
	if (!TestNotNull(TEXT("Captured bookmark"), Bookmark))
	{
		return false;
	}
	TestFalse(TEXT("Cannot transfer observer history"), Other->RestoreSnapshot(Bookmark));
	const auto Expected = Camera->EvaluateCamera(Sample(3, 80.));
	TestTrue(TEXT("Blend advanced"), Expected.bValid && Expected.BlendAlpha > Start.BlendAlpha);
	TestTrue(TEXT("Release after capture"), Camera->ReleaseRequest(Request));
	TestEqual(TEXT("Leave requested shot"), Camera->EvaluateCamera(Sample(4)).MainRig, Asset->DefaultRig);

	// Reuse the bookmark to detect accidental aliasing of live nodes or requests.
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		if (!TestTrue(TEXT("Restore bookmark"), Camera->RestoreSnapshot(Bookmark)))
		{
			return false;
		}
		TestEqual(TEXT("Restored result frame"), Camera->GetLastResult().Frame, Start.Frame);
		const auto Replayed = Camera->EvaluateCamera(Sample(3, 80.));
		TestTrue(TEXT("Request and blend restored"), Replayed.bValid && Replayed.MainRig == Shot->Name &&
			Replayed.PreviousRig == Expected.PreviousRig && Replayed.BlendAlpha == Expected.BlendAlpha);
		TestTrue(TEXT("Damping and visual noise restored"), Replayed.Gameplay.Location.Equals(Expected.Gameplay.Location) &&
			Replayed.Visual.Location.Equals(Expected.Visual.Location) && Replayed.Visual.Rotation.Equals(Expected.Visual.Rotation));
	}
	TestTrue(TEXT("Switch asset"), Camera->SetCameraAsset(MakeAsset()));
	TestFalse(TEXT("Cannot restore earlier asset revision"), Camera->RestoreSnapshot(Bookmark));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraSessionRequestsTest, "DreamCamera.Session.Requests",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraSessionRequestsTest::RunTest(const FString&)
{
	using namespace DreamCameraSessionTests;
	auto* Asset = MakeAsset();
	const FName First = AddRig(Asset, TEXT("Near"))->Name;
	const FName Second = AddRig(Asset, TEXT("Far"))->Name;
	auto* A = NewObject<UDreamCameraComponent>();
	auto* B = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install observers"), A->SetCameraAsset(Asset) && B->SetCameraAsset(Asset)))
	{
		return false;
	}
	auto* Owner = NewObject<UDreamCameraRig>();
	const auto Near = A->RequestRig(A, First, 5);
	const auto Foreign = B->RequestRig(B, Second, 5);
	TestTrue(TEXT("Observers issue handles"), Near.IsValid() && Foreign.IsValid());
	TestFalse(TEXT("Foreign release rejected"), B->ReleaseRequest(Near));
	TestFalse(TEXT("Foreign replacement rejected"), A->ReplaceRig(Foreign, Second));
	TestEqual(TEXT("Other observer untouched"), B->EvaluateCamera(Sample(1)).MainRig, Second);
	TestEqual(TEXT("Original request untouched"), A->EvaluateCamera(Sample(1)).MainRig, First);
	TestFalse(TEXT("Unknown request rejected"), A->RequestRig(A, TEXT("Missing"), 100).IsValid());
	const auto Far = A->RequestRig(Owner, Second, 5);
	const auto Lower = A->RequestRig(A, Asset->DefaultRig, 4);
	TestTrue(TEXT("Two more requests"), Far.IsValid() && Lower.IsValid());
	TestEqual(TEXT("Latest equal priority wins over older and lower"), A->EvaluateCamera(Sample(2)).MainRig, Second);
	TestTrue(TEXT("Release winner"), A->ReleaseRequest(Far));
	TestEqual(TEXT("Resume previous request"), A->EvaluateCamera(Sample(3)).MainRig, First);
	const auto Again = A->RequestRig(Owner, Second, 5);
	TestTrue(TEXT("Reentry has a fresh handle"), Again.IsValid() && !(Again == Far));
	TestFalse(TEXT("Stale handle cannot release reentry"), A->ReleaseRequest(Far));
	TestEqual(TEXT("Reentered shot"), A->EvaluateCamera(Sample(4)).MainRig, Second);
	Owner->MarkAsGarbage();
	TestEqual(TEXT("Invalid owner drops its request"), A->EvaluateCamera(Sample(5)).MainRig, First);
	TestFalse(TEXT("Expired request removed"), A->ReleaseRequest(Again));
	TestEqual(TEXT("Release all for remaining owner"), A->ReleaseOwner(A), 2);
	TestEqual(TEXT("Restore default"), A->EvaluateCamera(Sample(6)).MainRig, Asset->DefaultRig);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraSessionGraphTest, "DreamCamera.Session.Graph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraSessionGraphTest::RunTest(const FString&)
{
	using namespace DreamCameraSessionTests;
	auto* Asset = MakeAsset();
	auto* Root = Asset->FindRig(Asset->DefaultRig);
	auto* Filter = AddRig(Asset, TEXT("Filter"));
	AddNode<UDreamCameraDampingNode>(Filter)->PositionHalfLife = Step;
	AddNode<UDreamCameraIncludeNode>(Root)->Rig = Filter->Name;
	AddNode<UDreamCameraOffsetNode>(Root)->Offset.X = 40.;
	AddNode<UDreamCameraIncludeNode>(Root)->Rig = Filter->Name;

	FString Error;
	auto* Camera = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Multiple include sites are legal"), Asset->ValidateGraph(Error)) ||
		!TestTrue(TEXT("Install graph"), Camera->SetCameraAsset(Asset)))
	{
		return false;
	}
	const auto First = Camera->EvaluateCamera(Sample(1));
	const auto Second = Camera->EvaluateCamera(Sample(2, 80.));
	TestTrue(TEXT("Both filter instances initialize"), First.bValid && First.Gameplay.Location.Equals(FVector(40., 0., 0.)));
	// Each site has its own history. Site one goes 0 -> 40, site two goes 40 -> 60.
	TestTrue(TEXT("Repeated includes keep separate history"), Second.bValid && Second.Gameplay.Location.Equals(FVector(60., 0., 0.)));

	auto Reject = [&](const TCHAR* Reason)
	{
		Error.Reset();
		TestTrue(Reason, !Asset->ValidateGraph(Error) && !Error.IsEmpty());
	};
	auto* Slot = AddNode<UDreamCameraSlotNode>(Filter);
	Slot->Slot = TEXT("Lens");
	auto* Include = NewObject<UDreamCameraIncludeNode>(Slot);
	Slot->Defaults.Add(Include);
	Include->Rig = Root->Name;
	Reject(TEXT("Indirect include cycle through slot defaults"));
	auto* Live = NewObject<UDreamCameraComponent>();
	auto* Valid = MakeAsset();
	Live->SetCameraAsset(Valid);
	Live->EvaluateCamera(Sample(8));
	TestFalse(TEXT("Component rejects cyclic asset"), Live->SetCameraAsset(Asset));
	TestTrue(TEXT("Failed replacement preserves session"), Live->CameraAsset == Valid && Live->GetLastResult().Frame == 8);
	Include->Rig = Filter->Name;
	Reject(TEXT("Self include"));
	Include->Rig = TEXT("Absent");
	Reject(TEXT("Missing include"));
	Slot->Defaults.Reset();
	Slot->Slot = NAME_None;
	Reject(TEXT("Unnamed slot"));
	Filter->Nodes.Pop();
	Asset->VisualRig = TEXT("Absent");
	Reject(TEXT("Unknown layer"));
	Asset->VisualRig = NAME_None;
	Asset->Rules.AddDefaulted_GetRef().To = TEXT("Absent");
	Reject(TEXT("Unknown transition target"));
	Asset->Rules.Reset();
	Root->Nodes.Add(nullptr);
	Reject(TEXT("Null node"));
	Root->Nodes.Pop();
	AddRig(Asset, Filter->Name);
	Reject(TEXT("Duplicate rig"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraSessionLayersTest, "DreamCamera.Session.Layers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraSessionLayersTest::RunTest(const FString&)
{
	using namespace DreamCameraSessionTests;
	auto* Asset = MakeAsset();
	auto* Base = AddRig(Asset, TEXT("Base"));
	Asset->BaseRig = Base->Name;
	AddNode<UDreamCameraFOVNode>(Base)->FieldOfView = 82.f;
	auto* Global = AddRig(Asset, TEXT("Global"));
	Asset->GlobalRig = Global->Name;
	AddNode<UDreamCameraOffsetNode>(Global)->Offset.X = 4.;
	auto* Visual = AddRig(Asset, TEXT("Visual"));
	Asset->VisualRig = Visual->Name;
	AddNode<UDreamCameraOffsetNode>(Visual)->Offset.Z = 8.;
	auto* Modifier = AddRig(Asset, TEXT("Impulse"));
	AddNode<UDreamCameraOffsetNode>(Modifier)->Offset.Y = 12.;

	auto* Slot = AddNode<UDreamCameraSlotNode>(Asset->FindRig(Asset->DefaultRig));
	Slot->Slot = TEXT("Lens");
	auto* DefaultLens = NewObject<UDreamCameraFOVNode>(Slot);
	DefaultLens->FieldOfView = 70.f;
	Slot->Defaults.Add(DefaultLens);
	auto* Lens = NewObject<UDreamCameraSessionProbe>(Asset);
	Lens->Stage = EDreamCameraStage::Named;
	Lens->Slot = Slot->Slot;
	Lens->Label = TEXT("Zoom");
	Lens->Weight = .5f;
	Lens->WriteMask = static_cast<int32>(EDreamCameraFields::FieldOfView);
	Lens->bReplaceDefault = true;
	Asset->Executors.Add(Lens);

	auto* Camera = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install layers"), Camera->SetCameraAsset(Asset)))
	{
		return false;
	}
	auto* Hook = NewObject<UDreamCameraSessionProbe>();
	Hook->Stage = EDreamCameraStage::PostBlend;
	Hook->WriteMask = static_cast<int32>(EDreamCameraFields::FocusDistance);
	const auto Token = Camera->RegisterExecutor(Camera, Hook);
	const auto Impulse = Camera->PlayModifier(Camera, Modifier->Name, .5f);
	TestTrue(TEXT("Dynamic hook and modifier registered"), Token.IsValid() && Impulse.IsValid());
	const auto Result = Camera->EvaluateCamera(Sample(1));
	TestTrue(TEXT("Global follows main, visual stays separate"), Result.bValid &&
		Result.Gameplay.Location.Equals(FVector(4., 0., 0.)) && Result.Visual.Location.Equals(FVector(4., 6., 8.)));
	TestEqual(TEXT("Default then half strength extension"), Result.Gameplay.FieldOfView, 80.f);
	TestEqual(TEXT("Allowed hook field"), Result.Gameplay.FocusDistance, 80.f);
	TestTrue(TEXT("Other writes denied"), Result.Gameplay.Pivot.IsNearlyZero() && Result.Gameplay.Rotation.IsNearlyZero());
	TestTrue(TEXT("Release dynamic hook"), Camera->ReleaseRequest(Token));
	TestTrue(TEXT("Release modifier"), Camera->ReleaseRequest(Impulse));
	const auto Released = Camera->EvaluateCamera(Sample(2));
	TestTrue(TEXT("Only persistent layers remain"), Released.Gameplay.FocusDistance == 0.f &&
		Released.Visual.Location.Equals(FVector(4., 0., 8.)));

	Slot->bAllowReplacement = true;
	TestTrue(TEXT("Recompile with replacement enabled"), Camera->SetCameraAsset(Asset));
	const auto Replaced = Camera->EvaluateCamera(Sample(3));
	TestEqual(TEXT("Authorized replacement skips default and modifies base lens"), Replaced.Gameplay.FieldOfView, 92.f);
	TestTrue(TEXT("Disable replacement by label"), Camera->SetNodeEnabled(Lens->Label, false));
	TestEqual(TEXT("Disabled replacement restores default"), Camera->EvaluateCamera(Sample(4)).Gameplay.FieldOfView, 70.f);
	Lens->WriteMask = 0;
	TestTrue(TEXT("Recompile read-only extension"), Camera->SetCameraAsset(Asset));
	TestEqual(TEXT("No write rights cannot suppress default"), Camera->EvaluateCamera(Sample(5)).Gameplay.FieldOfView, 70.f);
	Hook->Stage = EDreamCameraStage::Named;
	TestFalse(TEXT("Named extension requires a slot"), Camera->RegisterExecutor(Camera, Hook).IsValid());
	Hook->Slot = TEXT("OtherSlot");
	TestTrue(TEXT("Register extension for another slot"), Camera->RegisterExecutor(Camera, Hook).IsValid());
	TestEqual(TEXT("Different slot never runs"), Camera->EvaluateCamera(Sample(6)).Gameplay.FocusDistance, 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraSessionReplayTest, "DreamCamera.Session.Replay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraSessionReplayTest::RunTest(const FString&)
{
	using namespace DreamCameraSessionTests;
	auto* Asset = MakeAsset();
	Asset->bCollision = true;
	Asset->Collision.bPredict = false;
	Asset->Collision.Padding = 2.f;
	auto* Main = Asset->FindRig(Asset->DefaultRig);
	AddNode<UDreamCameraDampingNode>(Main)->PositionHalfLife = Step;
	AddNode<UDreamCameraBoomNode>(Main)->Length = 100.f;
	auto* Visual = AddRig(Asset, TEXT("PullBack"));
	Asset->VisualRig = Visual->Name;
	AddNode<UDreamCameraOffsetNode>(Visual)->Offset.X = -100.;

	auto* Live = NewObject<UDreamCameraComponent>();
	auto* Replay = NewObject<UDreamCameraComponent>();
	if (!TestTrue(TEXT("Install sweep observers"), Live->SetCameraAsset(Asset) && Replay->SetCameraAsset(Asset)))
	{
		return false;
	}
	// The probe centre can reach X = -140. Only the visual push crosses this plane.
	int32 Calls = 0;
	auto Wall = [&](const FVector& From, const FVector& To, float)
	{
		++Calls;
		return To.X <= -140. ? static_cast<float>(From.X + 140.) : -1.f;
	};
	Live->EvaluateWithSweep(Sample(1, 32.), Wall);
	Replay->EvaluateWithSweep(Sample(1, 32.), Wall);
	const auto Input = Sample(2);
	Calls = 0;
	const auto Expected = Live->EvaluateWithSweep(Input, Wall);
	const auto Queries = Live->GetLastSweeps();
	if (!TestTrue(TEXT("Visual translation is swept again"), Expected.bValid && Queries.Num() >= 2 &&
		Queries.Num() == Calls && Expected.TraceCount == Calls))
	{
		return false;
	}
	TestTrue(TEXT("Only the visual eye is retracted"), Expected.Gameplay.Location.Equals(FVector(-84., 0., 0.), .001) &&
		Expected.Visual.Location.Equals(FVector(-138., 0., 0.), .001));
	TestTrue(TEXT("Display clearance uses the final sweep, prediction stays on the primary ray"),
		FMath::IsNearlyEqual(Expected.Clearance, Expected.ArmLength, .001f) &&
		Expected.Clearance > Expected.PredictedLimit && Expected.bBlocked);
	Live->EvaluateWithSweep(Input, Wall);
	TestEqual(TEXT("Duplicate frame makes no new queries"), Calls, Queries.Num());

	auto Bad = Queries;
	Bad.Last().To.Y += 15.;
	TestFalse(TEXT("Different segment rejected"), Replay->ReplayCamera(Input, Bad).bValid);
	Bad.Pop();
	TestFalse(TEXT("Truncated stream rejected"), Replay->ReplayCamera(Input, Bad).bValid);
	Bad = Queries;
	Bad.Add(Queries.Last());
	TestFalse(TEXT("Trailing query rejected"), Replay->ReplayCamera(Input, Bad).bValid);
	TestEqual(TEXT("Rejected streams never committed"), Replay->GetLastResult().Frame, int64(1));
	const auto Accepted = Replay->ReplayCamera(Input, Queries);
	TestTrue(TEXT("Retry uses untouched history and exact recorded hits"), Accepted.bValid &&
		Accepted.Frame == Expected.Frame && Accepted.Gameplay.Location.Equals(Expected.Gameplay.Location) &&
		Accepted.Visual.Location.Equals(Expected.Visual.Location) &&
		Accepted.Clearance == Expected.Clearance);
	const auto Open = Live->EvaluateWithSweep(Sample(3), [](const FVector&, const FVector&, float) { return -1.f; });
	TestTrue(TEXT("A free visual extension reports the full clear segment"),
		Open.bValid && !Open.bBlocked && Open.ArmLength > 100.f &&
		FMath::IsNearlyEqual(Open.Clearance, Open.ArmLength, .001f));
	return true;
}

#endif
