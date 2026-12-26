#include "DreamCameraNodes.h"

#include "Math/RotationMatrix.h"

namespace DreamCameraNodes
{
	static FVector UpAxis(const FDreamCameraContext& Context)
	{
		const FVector Axis = Context.Up.GetSafeNormal();
		return Axis.IsNearlyZero() ? FVector::UpVector : Axis;
	}

	static FVector Velocity(const FDreamCameraContext& Context, bool bPlanar)
	{
		return bPlanar ? FVector::VectorPlaneProject(Context.Velocity, UpAxis(Context)) : Context.Velocity;
	}

	static float Scalar(const FDreamCameraContext& Context, FName Name, float Fallback)
	{
		const float Value = Name.IsNone() ? Fallback : Context.Scalar(Name, Fallback);
		return FMath::IsFinite(Value) ? Value : Fallback;
	}

	static float Lens(float Value)
	{
		return FMath::Clamp(Value, 1.f, 175.f);
	}

	static float Alpha(float HalfLife, float DeltaSeconds)
	{
		return HalfLife <= 0.f ? 1.f : 1.f - FMath::Exp2(-FMath::Max(0.f, DeltaSeconds) / HalfLife);
	}

	static float Sample(const FRuntimeFloatCurve& Curve, float Speed)
	{
		const FRichCurve* Keys = Curve.GetRichCurveConst();
		return Keys && Keys->GetNumKeys() > 0 ? Keys->Eval(Speed) : 0.f;
	}
}

void UDreamCameraPivotNode::Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose)
{
	FRotator Base = FRotator::ZeroRotator;
	switch (RotationSource)
	{
	case EDreamCameraRotationSource::Control: Base = Context.ControlRotation; break;
	case EDreamCameraRotationSource::Facing: Base = Context.Facing; break;
	case EDreamCameraRotationSource::Fixed: break;
	case EDreamCameraRotationSource::Incoming: Base = Pose.Rotation; break;
	case EDreamCameraRotationSource::Aim: Base = Context.AimRotation; break;
	}
	Pose.Pivot = (bUseTarget && Context.bHasTarget ? Context.Target : Context.Origin) + Offset;
	Pose.Location = Pose.Pivot;
	Pose.Rotation = (Base.Quaternion() * RotationOffset.Quaternion()).Rotator();
}

void UDreamCameraOffsetNode::Evaluate_Implementation(const FDreamCameraContext&, FDreamCameraPose& Pose)
{
	const FVector Delta = bLocalSpace ? Pose.Rotation.RotateVector(Offset) : Offset;
	Pose.Location += Delta;
	if (bMovePivot)
	{
		Pose.Pivot += Delta;
	}
}

void UDreamCameraBoomNode::Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose)
{
	const float Distance = FMath::Max(0.f, DreamCameraNodes::Scalar(Context, LengthScalar, Length));
	Pose.Location = Pose.Pivot + Pose.Rotation.RotateVector(SocketOffset - FVector(Distance, 0., 0.));
}

void UDreamCameraFOVNode::Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose)
{
	Pose.FieldOfView = DreamCameraNodes::Lens(DreamCameraNodes::Scalar(Context, FOVScalar, FieldOfView));
}

void UDreamCameraVelocityLeadNode::Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose)
{
	const double Time = FMath::Max(0.f, LeadSeconds);
	FVector Delta = Context.Velocity * Time;
	if (bUseAcceleration)
	{
		Delta += Context.Acceleration * (0.5 * Time * Time);
	}
	if (bPlanar)
	{
		Delta = FVector::VectorPlaneProject(Delta, DreamCameraNodes::UpAxis(Context));
	}
	Delta = Delta.GetClampedToMaxSize(FMath::Max(0.f, MaxDistance));
	Pose.Location += Delta;
	Pose.Pivot += Delta;
}

void UDreamCameraSpeedResponseNode::Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose)
{
	const float Speed = static_cast<float>(DreamCameraNodes::Velocity(Context, bPlanar).Size());
	Pose.FieldOfView = DreamCameraNodes::Lens(Pose.FieldOfView + DreamCameraNodes::Sample(FOVDelta, Speed));
	Pose.Location -= Pose.Rotation.Vector() * DreamCameraNodes::Sample(Pullback, Speed);
}

void UDreamCameraLookAtNode::Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose)
{
	const FVector ToTarget = Context.Target - Pose.Location;
	if (!Context.bHasTarget || Weight <= 0.f || ToTarget.IsNearlyZero())
	{
		return;
	}

	const double Aspect = Context.AspectRatio > UE_SMALL_NUMBER ? Context.AspectRatio : 16. / 9.;
	const double TanX = FMath::Tan(FMath::DegreesToRadians(0.5 * DreamCameraNodes::Lens(Pose.FieldOfView)));
	const double TanY = TanX / Aspect;
	const FQuat View = Pose.Rotation.Quaternion();
	const FVector Local = View.UnrotateVector(ToTarget);
	FVector2D Goal(FMath::Clamp(ScreenPoint.X, 0., 1.), FMath::Clamp(ScreenPoint.Y, 0., 1.));
	bool bNeedsTurn = true;
	if (Local.X > UE_SMALL_NUMBER)
	{
		// Keep each axis at its current coordinate until it crosses the closest edge.
		const FVector2D Projected(0.5 + 0.5 * Local.Y / (Local.X * TanX), 0.5 - 0.5 * Local.Z / (Local.X * TanY));
		const FVector2D HalfSize(FMath::Max(DeadZone.X, 0.), FMath::Max(DeadZone.Y, 0.));
		Goal.X = FMath::Clamp(Projected.X, FMath::Max(0., Goal.X - HalfSize.X), FMath::Min(1., Goal.X + HalfSize.X));
		Goal.Y = FMath::Clamp(Projected.Y, FMath::Max(0., Goal.Y - HalfSize.Y), FMath::Min(1., Goal.Y + HalfSize.Y));
		bNeedsTurn = !Projected.Equals(Goal, 1.e-7);
	}

	if (bNeedsTurn)
	{
		// The centered frame maps local X to the target. First rotate the desired
		// screen ray onto X so that projecting the final orientation recovers Goal.
		const FVector Ray(1., (2. * Goal.X - 1.) * TanX, (1. - 2. * Goal.Y) * TanY);
		const FVector Direction = ToTarget.GetSafeNormal();
		const FVector Up = DreamCameraNodes::UpAxis(Context);
		const FQuat Centered = FMath::Abs(Direction.Dot(Up)) > 0.99999
			? FRotationMatrix::MakeFromXY(Direction, View.GetRightVector()).ToQuat()
			: FRotationMatrix::MakeFromXZ(Direction, Up).ToQuat();
		const FQuat Desired = Centered * Ray.Rotation().Quaternion().Inverse();
		Pose.Rotation = FQuat::Slerp(View, Desired, FMath::Clamp(Weight, 0.f, 1.f)).Rotator();
	}
	if (bSetFocusDistance)
	{
		const double Depth = ToTarget.Dot(Pose.Rotation.Vector());
		if (Depth > 0.)
		{
			Pose.FocusDistance = static_cast<float>(Depth);
		}
	}
}

void UDreamCameraDampingNode::ResetState_Implementation()
{
	bInitialized = false;
	Previous = FDreamCameraPose{};
}

void UDreamCameraDampingNode::Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose)
{
	if (bInitialized && !Context.bCut)
	{
		const float Move = DreamCameraNodes::Alpha(PositionHalfLife, Context.DeltaSeconds);
		Pose.Location = FMath::Lerp(Previous.Location, Pose.Location, Move);
		if (bDampPivot)
		{
			Pose.Pivot = FMath::Lerp(Previous.Pivot, Pose.Pivot, Move);
		}
		if (RotationHalfLife > 0.f)
		{
			const float Turn = DreamCameraNodes::Alpha(RotationHalfLife, Context.DeltaSeconds);
			Pose.Rotation = FQuat::Slerp(Previous.Rotation.Quaternion(), Pose.Rotation.Quaternion(), Turn).Rotator();
		}
		Pose.FieldOfView = FMath::Lerp(Previous.FieldOfView, Pose.FieldOfView, DreamCameraNodes::Alpha(FOVHalfLife, Context.DeltaSeconds));
	}
	Previous = Pose;
	bInitialized = true;
}

void UDreamCameraRecenterNode::ResetState_Implementation()
{
	YawOffset = 0.;
}

void UDreamCameraRecenterNode::Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose)
{
	const float Strength = FMath::Clamp(DreamCameraNodes::Scalar(Context, StrengthScalar, 1.f), 0.f, 1.f);
	if (Context.bCut || Context.bManualLook || Strength <= 0.f || Context.InputIdleSeconds < IdleDelay)
	{
		ResetState_Implementation();
		return;
	}

	const FVector Up = DreamCameraNodes::UpAxis(Context);
	const FVector Movement = FVector::VectorPlaneProject(Context.Velocity, Up);
	const FVector Reference = bUseVelocity ? Movement : FVector::VectorPlaneProject(Context.Facing.Vector(), Up);
	const FVector Forward = FVector::VectorPlaneProject(Pose.Rotation.Vector(), Up);
	// Store the correction relative to a fresh upstream pose, so a static input
	// rotation can converge without writing back to the input provider.
	if (Movement.Size() >= MinSpeed && !Reference.IsNearlyZero() && !Forward.IsNearlyZero())
	{
		const double Desired = FMath::RadiansToDegrees(FMath::Atan2(Up.Dot(Forward.Cross(Reference)), Forward.Dot(Reference)));
		const double Error = FRotator::NormalizeAxis(Desired - YawOffset);
		const double MaxStep = FMath::Max(0.f, MaxDegreesPerSecond) * FMath::Max(0.f, Context.DeltaSeconds);
		const double Step = FMath::Clamp(Error * DreamCameraNodes::Alpha(HalfLife, Context.DeltaSeconds), -MaxStep, MaxStep);
		YawOffset = FRotator::NormalizeAxis(YawOffset + Step * Strength);
	}
	if (!FMath::IsNearlyZero(YawOffset))
	{
		Pose.Rotation = (FQuat(Up, FMath::DegreesToRadians(YawOffset)) * Pose.Rotation.Quaternion()).Rotator();
	}
}

void UDreamCameraNoiseNode::ResetState_Implementation()
{
	Phase = 0.;
}

void UDreamCameraNoiseNode::Evaluate_Implementation(const FDreamCameraContext& Context, FDreamCameraPose& Pose)
{
	if (Context.bCut)
	{
		ResetState_Implementation();
	}
	const float Level = Amplitude * DreamCameraNodes::Scalar(Context, AmplitudeScalar, 1.f);
	if (Frequency <= 0.f)
	{
		return;
	}
	Phase = FMath::Fmod(Phase + FMath::Max(0.f, Context.DeltaSeconds) * Frequency, 256.);
	if (Level <= 0.f)
	{
		return;
	}

	const auto Channel = [this, Level](int32 Index)
	{
		const double Shift = (static_cast<uint32>(Seed) % 65536u) * (0.03125 + Index * 0.001953125);
		return Level * FMath::PerlinNoise1D(static_cast<float>(Phase + Shift + 29.37 * Index));
	};
	const FQuat View = Pose.Rotation.Quaternion();
	const FVector Delta(TranslationAmplitude.X * Channel(1), TranslationAmplitude.Y * Channel(2), TranslationAmplitude.Z * Channel(3));
	const FRotator Shake(RotationAmplitude.Pitch * Channel(4), RotationAmplitude.Yaw * Channel(5), RotationAmplitude.Roll * Channel(6));
	Pose.Location += View.RotateVector(Delta);
	Pose.Rotation = (View * Shake.Quaternion()).Rotator();
}
