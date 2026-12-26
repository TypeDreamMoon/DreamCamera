#include "DreamCameraBlend.h"

#include "Curves/CurveFloat.h"

namespace DreamCameraBlend
{
	constexpr int32 CurveIntervals = 128;

	FDreamCameraPose SafePose(FDreamCameraPose Pose, const FDreamCameraPose& Fallback)
	{
		Pose.Sanitize(Fallback);
		// Keep finite but unrepresentable world coordinates out of distance and velocity math.
		if (Pose.Location.GetAbsMax() > 1.e18)
		{
			Pose.Location = Fallback.Location;
		}
		if (Pose.Pivot.GetAbsMax() > 1.e18)
		{
			Pose.Pivot = Fallback.Pivot;
		}
		return Pose;
	}

	FVector2D Handle(const FVector2D& Point, const FVector2D& Fallback)
	{
		return Point.ContainsNaN() ? Fallback : FVector2D(
			FMath::Clamp(Point.X, 0.0, 1.0), FMath::Clamp(Point.Y, 0.0, 1.0));
	}

	double Cubic(double U, double A, double B)
	{
		const double V = 1.0 - U;
		return U * (3.0 * V * V * A + U * (3.0 * V * B + U));
	}

	double Bezier(double Time, const FVector2D& A, const FVector2D& B)
	{
		// Invert the time coordinate. Bisection also handles vertical endpoint tangents.
		double Low = 0.0;
		double High = 1.0;
		for (int32 Index = 0; Index < 24; ++Index)
		{
			const double U = 0.5 * (Low + High);
			if (Cubic(U, A.X, B.X) < Time)
			{
				Low = U;
			}
			else
			{
				High = U;
			}
		}
		return Cubic(0.5 * (Low + High), A.Y, B.Y);
	}

	bool Sample(const UCurveFloat* Curve, TArray<float>& Out)
	{
		if (!IsValid(Curve))
		{
			return false;
		}
		const double Begin = Curve->GetFloatValue(0.0f);
		const double Range = Curve->GetFloatValue(1.0f) - Begin;
		if (!FMath::IsFinite(Range) || FMath::Abs(Range) < 1.e-6)
		{
			return false;
		}
		Out.Reserve(CurveIntervals + 1);
		for (int32 Index = 0; Index <= CurveIntervals; ++Index)
		{
			const float Time = static_cast<float>(Index) / CurveIntervals;
			const double Value = (Curve->GetFloatValue(Time) - Begin) / Range;
			if (!FMath::IsFinite(Value))
			{
				Out.Reset();
				return false;
			}
			Out.Add(static_cast<float>(FMath::Clamp(Value, 0.0, 1.0)));
		}
		return true;
	}

	FVector Orbit(const FVector& From, const FVector& To, double Alpha)
	{
		const double RadiusA = From.Size();
		const double RadiusB = To.Size();
		if (FMath::Min(RadiusA, RadiusB) < 1.e-4)
		{
			return FMath::Lerp(From, To, Alpha);
		}
		const FVector A = From / RadiusA;
		const FVector B = To / RadiusB;
		const FVector Cross = FVector::CrossProduct(A, B);
		const double Sine = Cross.Size();
		const double Cosine = FVector::DotProduct(A, B);
		FVector Axis;
		if (Sine > 1.e-10)
		{
			Axis = Cross / Sine;
		}
		else
		{
			// At opposite endpoints prefer a horizontal orbit with a deterministic pole fallback.
			const FVector Up = FMath::Abs(A.Z) < 0.99 ? FVector::UpVector : FVector::RightVector;
			Axis = (Up - A * FVector::DotProduct(A, Up)).GetSafeNormal();
		}
		const FQuat Sweep(Axis, FMath::Atan2(Sine, Cosine) * Alpha);
		return Sweep.RotateVector(A) * FMath::Lerp(RadiusA, RadiusB, Alpha);
	}

	FDreamCameraPose Between(const FDreamCameraPose& A, const FDreamCameraPose& B, double Weight, bool bOrbit)
	{
		FDreamCameraPose Pose;
		Pose.Pivot = FMath::Lerp(A.Pivot, B.Pivot, Weight);
		Pose.Location = bOrbit
			? Pose.Pivot + Orbit(A.Location - A.Pivot, B.Location - B.Pivot, Weight)
			: FMath::Lerp(A.Location, B.Location, Weight);
		Pose.Rotation = FQuat::Slerp(A.Rotation.Quaternion(), B.Rotation.Quaternion(), Weight).Rotator();
		Pose.FieldOfView = static_cast<float>(FMath::Lerp(double(A.FieldOfView), double(B.FieldOfView), Weight));
		Pose.FocusDistance = static_cast<float>(FMath::Lerp(double(A.FocusDistance), double(B.FocusDistance), Weight));
		return Pose;
	}
}

void FDreamCameraBlendState::Reset(const FDreamCameraPose& Pose)
{
	*this = FDreamCameraBlendState();
	Output = DreamCameraBlend::SafePose(Pose, FDreamCameraPose());
	bInitialized = true;
}

void FDreamCameraBlendState::Start(const FDreamCameraTransition& Settings)
{
	Duration = bInitialized && FMath::IsFinite(Settings.Duration) && Settings.Duration > 0.0f
		? Settings.Duration : 0.0;
	Elapsed = 0.0;
	Alpha = IsActive() ? 0.0f : 1.0f;
	Origin = Output;
	Mode = Settings.Mode;
	bFramePivot = Mode == EDreamCameraBlend::Orbit && Settings.bFramePivot;
	bCarry = IsActive() && Settings.bPreserveVelocity && bHasMotion;
	Launch = bCarry ? Velocity : FMotion();
	Samples.Reset();

	if (!IsActive())
	{
		// Cutting to a new shot must not count as camera motion.
		bHasMotion = false;
		bInitialized = false;
		return;
	}
	if (Mode == EDreamCameraBlend::Curve && !DreamCameraBlend::Sample(Settings.Curve.Get(), Samples))
	{
		Mode = EDreamCameraBlend::Smooth;
	}
	Handle1 = DreamCameraBlend::Handle(Settings.ControlPoint1, FVector2D(0.25, 0.1));
	Handle2 = DreamCameraBlend::Handle(Settings.ControlPoint2, FVector2D(0.25, 1.0));
	Response = FMath::IsFinite(Settings.SpringResponse) ? FMath::Clamp(Settings.SpringResponse, 1.0f, 32.0f) : 7.0;
}

double FDreamCameraBlendState::Weight(double Time) const
{
	if (Time <= 0.0 || Time >= 1.0)
	{
		return FMath::Clamp(Time, 0.0, 1.0);
	}
	// Ease an authored nonzero initial slope into the incoming velocity, then resume
	// the original clock. Even a vertical cubic tangent starts with zero derivative.
	if (bCarry && Time < 0.25 && (Mode == EDreamCameraBlend::Linear ||
		Mode == EDreamCameraBlend::Curve || Mode == EDreamCameraBlend::CubicBezier))
	{
		const double U = Time * 4.0;
		Time *= U * U * U * (4.0 - 3.0 * U);
	}
	switch (Mode)
	{
	case EDreamCameraBlend::Linear:
		return Time;
	case EDreamCameraBlend::CubicBezier:
		return DreamCameraBlend::Bezier(Time, Handle1, Handle2);
	case EDreamCameraBlend::Curve:
	{
		const double Index = Time * DreamCameraBlend::CurveIntervals;
		const int32 Left = FMath::Min(FMath::FloorToInt32(Index), DreamCameraBlend::CurveIntervals - 1);
		return FMath::Lerp(double(Samples[Left]), double(Samples[Left + 1]), Index - Left);
	}
	case EDreamCameraBlend::Spring:
	{
		// Closed-form critically damped response, corrected to arrive at rest at exactly T.
		const double X = Response * Time;
		const double Tail = FMath::Exp(-Response);
		const double Value = 1.0 - (1.0 + X) * FMath::Exp(-X);
		const double EndSlope = Response * Response * Tail;
		return FMath::Clamp((Value + EndSlope * Time * Time * (1.0 - Time)) /
			(1.0 - (1.0 + Response) * Tail), 0.0, 1.0);
	}
	case EDreamCameraBlend::Inertial:
		return Time * Time * Time * (10.0 + Time * (6.0 * Time - 15.0));
	default:
		return Time * Time * (3.0 - 2.0 * Time);
	}
}

FDreamCameraPose FDreamCameraBlendState::Evaluate(const FDreamCameraPose& Target, double Time, double BlendWeight) const
{
	FDreamCameraPose Pose = DreamCameraBlend::Between(Origin, Target, BlendWeight,
		Mode == EDreamCameraBlend::Orbit && !bFramePivot);
	if (bFramePivot)
	{
		// An independent spherical eye path and quaternion path can disagree
		// about where the subject should appear. Interpolate authored bearing
		// in camera space instead, keeping horizon roll under author control.
		Pose.Rotation = Origin.Rotation + (Target.Rotation - Origin.Rotation).GetNormalized() * BlendWeight;
	}
	if (bCarry)
	{
		// A displacement basis with unit initial derivative and zero final value and slope.
		// Bound the carry window on long dissolves so velocity cannot accumulate for seconds.
		const double Seconds = Time * Duration;
		auto CarryFor = [this, Time, Seconds](double Window)
		{
			const double U = FMath::Min(1.0, Seconds / Window);
			const double V = 1.0 - U;
			const double Basis = Seconds * V * V;
			if (Mode == EDreamCameraBlend::Inertial)
			{
				return Basis * V * (1.0 + 3.0 * U);
			}
			return Mode == EDreamCameraBlend::Spring ? Basis * FMath::Exp(-Response * Time) : Basis;
		};
		const double Window = FMath::Min(Duration, 0.5);
		const double Carry = CarryFor(Window);
		// Reduce the decay window for a whip pan so its tangent cannot add a full revolution.
		const double Spin = Launch.Angular.Size();
		const double AngularCarry = Spin * Window > UE_DOUBLE_PI ? CarryFor(UE_DOUBLE_PI / Spin) : Carry;
		Pose.Location += Launch.Linear * Carry;
		Pose.Pivot += Launch.Pivot * Carry;
		Pose.Rotation = (FQuat::MakeFromRotationVector(Launch.Angular * AngularCarry) * Pose.Rotation.Quaternion()).GetNormalized().Rotator();
		Pose.FieldOfView = static_cast<float>(Pose.FieldOfView + Launch.Fov * Carry);
		Pose.FocusDistance = static_cast<float>(Pose.FocusDistance + Launch.Focus * Carry);
	}
	if (bFramePivot)
	{
		const FVector A = Origin.Rotation.UnrotateVector(Origin.Location - Origin.Pivot);
		const FVector B = Target.Rotation.UnrotateVector(Target.Location - Target.Pivot);
		Pose.Location = Pose.Pivot + Pose.Rotation.RotateVector(DreamCameraBlend::Orbit(A, B, BlendWeight));
	}
	return DreamCameraBlend::SafePose(Pose, Origin);
}

void FDreamCameraBlendState::RecordMotion(const FDreamCameraPose& Previous, double Seconds)
{
	if (Seconds < 1.e-6)
	{
		return;
	}
	Velocity.Linear = (Output.Location - Previous.Location) / Seconds;
	Velocity.Pivot = (Output.Pivot - Previous.Pivot) / Seconds;
	FQuat Delta = Output.Rotation.Quaternion() * Previous.Rotation.Quaternion().Inverse();
	Delta.EnforceShortestArcWith(FQuat::Identity);
	Velocity.Angular = Delta.GetNormalized().ToRotationVector() / Seconds;
	Velocity.Fov = (double(Output.FieldOfView) - Previous.FieldOfView) / Seconds;
	Velocity.Focus = (double(Output.FocusDistance) - Previous.FocusDistance) / Seconds;
	bHasMotion = !Velocity.Linear.IsNearlyZero() || !Velocity.Pivot.IsNearlyZero() ||
		!Velocity.Angular.IsNearlyZero() || !FMath::IsNearlyZero(Velocity.Fov) || !FMath::IsNearlyZero(Velocity.Focus);
}

FDreamCameraPose FDreamCameraBlendState::Step(const FDreamCameraPose& Target, float DeltaSeconds)
{
	const FDreamCameraPose SafeTarget = DreamCameraBlend::SafePose(Target, Output);
	if (!bInitialized)
	{
		Reset(SafeTarget);
		return Output;
	}
	const double Delta = FMath::IsFinite(DeltaSeconds) && DeltaSeconds > 0.0f ? DeltaSeconds : 0.0;
	if (!IsActive())
	{
		const FDreamCameraPose Previous = Output;
		Output = SafeTarget;
		RecordMotion(Previous, Delta);
		return Output;
	}
	if (Delta <= 0.0)
	{
		return Output;
	}

	// Estimate the outgoing tangent on a short, fixed interval, independent of the
	// rendering rate. Interpolate the live target over that interval as well.
	const bool bFirst = Elapsed == 0.0;
	const double Interval = FMath::Min(Delta, 1.0 / 480.0);
	const double SampleTime = Elapsed + Delta;
	Elapsed = SampleTime >= Duration * (1.0 - 1.e-7) ? Duration : SampleTime;
	const double Time = Elapsed / Duration;
	const double BlendWeight = Weight(Time);
	Alpha = static_cast<float>(BlendWeight);
	Output = IsActive() ? Evaluate(SafeTarget, Time, BlendWeight) : SafeTarget;

	const FDreamCameraPose EarlierTarget = bFirst ? SafeTarget
		: DreamCameraBlend::Between(PreviousTarget, SafeTarget, 1.0 - Interval / Delta, false);
	const double EarlierTime = FMath::Clamp((SampleTime - Interval) / Duration, 0.0, 1.0);
	const FDreamCameraPose Earlier = EarlierTime >= 1.0 ? EarlierTarget
		: Evaluate(EarlierTarget, EarlierTime, Weight(EarlierTime));
	RecordMotion(Earlier, Interval);
	PreviousTarget = SafeTarget;
	return Output;
}
