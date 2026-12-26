#include "DreamCameraManagerTests.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "DreamCameraComponent.h"
#include "DreamCameraNodes.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

namespace DreamCameraManagerTests
{
	static constexpr float Step = 1.f / 60.f;

	static ADreamPlayerCameraManager* SpawnManager(UWorld* World)
	{
		// AActor only dispatches BlueprintNativeEvent calls in an initialized
		// world. Keep the real reflected path through the subject interface.
		World->InitializeActorsForPlay(FURL());
		auto* Controller = World->SpawnActor<APlayerController>();
		auto* Manager = World->SpawnActor<ADreamPlayerCameraManager>();
		if (!Controller || !Manager)
		{
			return nullptr;
		}
		// This isolated world has no local player or replicated camera updates.
		Manager->bUseClientSideCameraUpdates = false;
		Controller->PlayerCameraManager = Manager;
		Manager->InitializeFor(Controller);
		return Manager;
	}

	static UDreamCameraAsset* MakeRecipe(UObject* Outer, bool bCollision)
	{
		auto* Asset = NewObject<UDreamCameraAsset>(Outer);
		auto* Rig = NewObject<UDreamCameraRig>(Asset);
		Rig->Name = TEXT("Follow");
		Asset->Rigs.Add(Rig);
		Asset->DefaultRig = Rig->Name;
		Asset->bCollision = bCollision;
		Asset->Collision.bPredict = false;
		Asset->Collision.Radius = 4.f;
		auto* Pivot = NewObject<UDreamCameraPivotNode>(Rig);
		Pivot->Offset = FVector::ZeroVector;
		Rig->Nodes.Add(Pivot);
		auto* Boom = NewObject<UDreamCameraBoomNode>(Rig);
		Boom->Length = 250.f;
		Rig->Nodes.Add(Boom);
		return Asset;
	}

	static void AddBlocker(AActor* Actor, double X)
	{
		auto* Box = NewObject<UBoxComponent>(Actor);
		Actor->SetRootComponent(Box);
		Box->InitBoxExtent(FVector(20.));
		Box->SetWorldLocation(FVector(X, 0., 0.));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetGenerateOverlapEvents(true); // Keep physics creation synchronous in this unticked world.
		Box->SetCollisionResponseToAllChannels(ECR_Ignore);
		Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
		Box->RegisterComponent();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraManagerLifecycleTest, "DreamCamera.Manager.TargetLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraManagerLifecycleTest::RunTest(const FString&)
{
	using namespace DreamCameraManagerTests;
	auto* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Manager = SpawnManager(World);
	auto* A = World->SpawnActor<ADreamCameraManagerTestSubject>();
	auto* B = World->SpawnActor<ADreamCameraManagerTestSubject>();
	auto* Plain = World->SpawnActor<ACameraActor>();
	if (!TestTrue(TEXT("Manager and targets"), Manager && A && B && Plain)) return false;
	auto* Recipe = MakeRecipe(Manager, false);
	A->Recipe = Recipe;
	B->Recipe = Recipe;
	Plain->GetCameraComponent()->SetFieldOfView(64.f);
	auto Count = [Manager]()
	{
		TArray<UDreamCameraComponent*> Owned;
		Manager->GetComponents(Owned);
		return Owned.Num();
	};

	Manager->SetViewTarget(A);
	Manager->UpdateCamera(Step);
	auto* Initial = Manager->FindObserver(A);
	if (!TestTrue(TEXT("One observer for A"), IsValid(Initial) && Count() == 1)) return false;
	FViewTargetTransitionParams Blend;
	Blend.BlendTime = Step * 2.f;
	Blend.bLockOutgoing = true;
	Manager->SetViewTarget(B, Blend);
	Manager->UpdateCamera(Step);
	TestTrue(TEXT("Preserve both observers while blending"), Manager->FindObserver(A) == Initial &&
		Manager->FindObserver(B) && Count() == 2);
	Manager->UpdateCamera(Step * 2.f);
	TestTrue(TEXT("Outgoing observer destroyed after blend"), !IsValid(Initial) && !Manager->FindObserver(A) &&
		Manager->FindObserver(B) && Count() == 1);

	for (int32 Index = 0; Index < 12; ++Index)
	{
		auto* Target = Index % 2 == 0 ? A : B;
		Manager->SetViewTarget(Target);
		Manager->UpdateCamera(Step);
		TestTrue(TEXT("Cut leaves only the active observer"), Manager->FindObserver(Target) && Count() == 1);
	}
	Manager->SetViewTarget(Plain);
	Manager->UpdateCamera(Step);
	TestTrue(TEXT("Camera actor uses its own lens and releases managed views"), !Manager->FindObserver(B) &&
		Count() == 0 && FMath::IsNearlyEqual(Manager->GetCameraCacheView().FOV, 64.f));
	Manager->SetViewTarget(A);
	Manager->UpdateCamera(Step);
	auto* Current = Manager->FindObserver(A);
	if (!TestNotNull(TEXT("Return to a subject"), Current)) return false;
	// This synchronous test stays inside one engine frame. Reset only the
	// observer cache so the provider is consulted again without changing global time.
	Current->ResetCamera();
	A->Recipe = nullptr;
	Manager->UpdateCamera(Step);
	TestTrue(TEXT("Null recipe restores native camera and releases observer"), !Manager->FindObserver(A) &&
		!IsValid(Current) && Count() == 0 && Manager->GetCameraCacheView().Location.Equals(A->GetActorLocation()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamCameraManagerSweepTest, "DreamCamera.Manager.SubjectCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDreamCameraManagerSweepTest::RunTest(const FString&)
{
	using namespace DreamCameraManagerTests;
	auto* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Manager = SpawnManager(World);
	auto* Subject = World->SpawnActor<ADreamCameraManagerTestSubject>();
	auto* Wall = World->SpawnActor<AActor>();
	if (!TestTrue(TEXT("Manager, subject and wall"), Manager && Subject && Wall)) return false;
	Subject->Recipe = MakeRecipe(Subject, true);
	AddBlocker(Subject, 0.);
	AddBlocker(Wall, -150.);
	FHitResult Hit;
	TestTrue(TEXT("An unfiltered query hits the subject first"), World->LineTraceSingleByChannel(
		Hit, FVector(70., 0., 0.), FVector(-250., 0., 0.), ECC_Camera) && Hit.GetActor() == Subject);

	Manager->SetViewTarget(Subject);
	Manager->UpdateCamera(Step);
	auto* Observer = Manager->FindObserver(Subject);
	if (!TestNotNull(TEXT("Subject observer"), Observer)) return false;
	const auto Live = Observer->GetLastResult();
	TestTrue(TEXT("Ignore the subject but stop at the wall"), Live.bValid && Live.bBlocked &&
		Live.ArmLength > 120.f && Live.ArmLength < 130.f &&
		Live.Visual.Location.Equals(Manager->GetCameraCacheView().Location, .001));
	auto Next = Observer->GetLastContext();
	++Next.Frame;
	const auto Preview = Observer->PreviewCamera(Next);
	TestEqual(TEXT("Preview does not commit"), Observer->GetLastResult().Frame, Live.Frame);
	const auto Actual = Observer->EvaluateCamera(Next);
	TestTrue(TEXT("Manager, preview and committed observer use the same ignored target"),
		Preview.bValid && Actual.bValid && Preview.bBlocked && Actual.bBlocked &&
		Preview.Visual.Location.Equals(Live.Visual.Location, .001) &&
		Actual.Visual.Location.Equals(Preview.Visual.Location, .001));
	return true;
}

#endif
