#include "DreamCameraPresets.h"

#include "DreamCameraNodes.h"
#include "DreamCameraRig.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace DreamCameraPresets
{
	template <typename T>
	T* Add(UDreamCameraRig* Rig)
	{
		T* Node = NewObject<T>(Rig, NAME_None, RF_Transient);
		Rig->Nodes.Add(Node);
		return Node;
	}

	static void AddBoom(UDreamCameraRig* Rig, float Length, const FVector& Offset = FVector::ZeroVector)
	{
		auto* Boom = Add<UDreamCameraBoomNode>(Rig);
		Boom->Length = Length;
		Boom->SocketOffset = Offset;
		Boom->LengthScalar = TEXT("ArmLength");
	}

	static void AddLens(UDreamCameraRig* Rig, float FOV)
	{
		auto* Lens = Add<UDreamCameraFOVNode>(Rig);
		Lens->FieldOfView = FOV;
		Lens->FOVScalar = TEXT("FOV");
	}
}

UDreamCameraAsset* UDreamCameraPresets::CreatePreset(UObject* Outer, EDreamCameraPreset Preset)
{
	using namespace DreamCameraPresets;

	auto* Asset = NewObject<UDreamCameraAsset>(Outer ? Outer : GetTransientPackage(), NAME_None, RF_Transient);
	auto* Rig = NewObject<UDreamCameraRig>(Asset, NAME_None, RF_Transient);
	auto* Pivot = Add<UDreamCameraPivotNode>(Rig);
	Asset->bCollision = true;

	switch (Preset)
	{
	case EDreamCameraPreset::FirstPerson:
		Rig->Name = TEXT("FirstPerson");
		Pivot->Offset = FVector::ZeroVector;
		Asset->bCollision = false;
		AddLens(Rig, 90.f);
		break;
	case EDreamCameraPreset::Shoulder:
		Rig->Name = TEXT("Shoulder");
		AddBoom(Rig, 300.f, FVector(0., 35., 10.));
		AddLens(Rig, 80.f);
		break;
	case EDreamCameraPreset::TopDown:
		Rig->Name = TEXT("TopDown");
		Pivot->RotationSource = EDreamCameraRotationSource::Fixed;
		Pivot->RotationOffset = FRotator(-65., 45., 0.);
		Asset->bCollision = false;
		Add<UDreamCameraDampingNode>(Rig);
		AddBoom(Rig, 1200.f);
		AddLens(Rig, 55.f);
		break;
	case EDreamCameraPreset::Vehicle:
	{
		Rig->Name = TEXT("Vehicle");
		Pivot->RotationSource = EDreamCameraRotationSource::Facing;
		Pivot->RotationOffset.Pitch = -12.;
		auto* Lead = Add<UDreamCameraVelocityLeadNode>(Rig);
		Lead->LeadSeconds = 0.12f;
		Lead->MaxDistance = 180.f;
		Add<UDreamCameraDampingNode>(Rig);
		AddBoom(Rig, 550.f);
		AddLens(Rig, 78.f);
		auto* Response = Add<UDreamCameraSpeedResponseNode>(Rig);
		FRichCurve* Angle = Response->FOVDelta.GetRichCurve();
		Angle->AddKey(0.f, 0.f);
		Angle->AddKey(1200.f, 3.f);
		Angle->AddKey(3000.f, 10.f);
		FRichCurve* Distance = Response->Pullback.GetRichCurve();
		Distance->AddKey(0.f, 0.f);
		Distance->AddKey(1200.f, 15.f);
		Distance->AddKey(3000.f, 60.f);
		break;
	}
	case EDreamCameraPreset::OrbitTarget:
		Rig->Name = TEXT("OrbitTarget");
		Pivot->Offset = FVector::ZeroVector;
		Pivot->bUseTarget = true;
		AddBoom(Rig, 400.f);
		AddLens(Rig, 60.f);
		Add<UDreamCameraLookAtNode>(Rig)->bSetFocusDistance = true;
		break;
	default:
		return nullptr;
	}

	Asset->Rigs.Add(Rig);
	Asset->DefaultRig = Rig->Name;
	return Asset;
}
