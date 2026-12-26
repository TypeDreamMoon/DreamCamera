#include "DreamCameraClearance.h"

namespace DreamCamera::Clearance
{
// Extrapolate both endpoints relative to the pivot, preserving the requested arm length.
// This lets a turn anticipate an obstacle even when the subject is stationary.
static float Forecast(const FDreamCameraCollisionSettings& Settings,
	const FVector& Pivot, const FVector& Offset, const FVector& PivotRate, const FVector& OffsetRate,
	float Reach, float Current, TFunctionRef<float(const FVector&, const FVector&)> Measure)
{
	const FVector Travel = PivotRate.GetClampedToMaxSize(FMath::Max(0.f, Settings.MaxPivotSpeed));
	const FVector Swing = OffsetRate.GetClampedToMaxSize(FMath::Max(0.f, Settings.MaxSwingSpeed));
	if (Travel.SizeSquared() <= FMath::Square(Settings.PivotSpeedThreshold)
		&& Swing.SizeSquared() <= FMath::Square(Settings.SwingSpeedThreshold))
	{
		return Current;
	}

	const float Horizon = FMath::Max(0.001f, Settings.FalloffSeconds);
	const float Falloff = FMath::Clamp(Settings.MaxFalloff, 0.f, 1.f);
	float Target = Current;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const float Seconds = static_cast<float>(Settings.LookAheadSeconds[Index]);
		if (!FMath::IsFinite(Seconds) || Seconds <= 0.f)
		{
			continue;
		}

		const FVector PredictedPivot = Pivot + Travel * Seconds;
		const FVector Direction = (Offset + Swing * Seconds).GetSafeNormal();
		if (Direction.IsZero())
		{
			continue;
		}

		const float Free = Measure(PredictedPivot, PredictedPivot + Direction * Reach);
		// A hypothetical pivot inside the obstacle cannot supply a usable sight line.
		if (Free >= 1.f && Free < Target)
		{
			const float Discount = Falloff * FMath::SmoothStep(0.f, Horizon, Seconds);
			Target = FMath::Min(Target, FMath::Lerp(Free, Reach, Discount));
		}
	}
	return Target;
}

static float ContactHold(const FDreamCameraCollisionSettings& Settings,
	const FVector& Velocity, const FVector& Offset)
{
	const FVector Axis = Offset.GetSafeNormal2D();
	const float Across = Velocity.ContainsNaN() ? 0.f :
		FMath::Abs(static_cast<float>(Velocity.X * Axis.Y - Velocity.Y * Axis.X));
	const float Slow = static_cast<float>(Settings.LateralSpeedRange.X);
	const float Fast = static_cast<float>(Settings.LateralSpeedRange.Y);
	const float Blend = Fast > Slow ? FMath::SmoothStep(Slow, Fast, Across) : (Across > Slow ? 1.f : 0.f);
	return FMath::Lerp(static_cast<float>(Settings.GapHoldSeconds.X),
		static_cast<float>(Settings.GapHoldSeconds.Y), Blend);
}
}

void FDreamCameraClearanceState::Reset()
{
	*this = FDreamCameraClearanceState{};
}

bool FDreamCameraClearanceState::GetHistory(FDreamCameraClearanceHistory& Out) const
{
	if (!bInitialized) return false;
	Out.Pivot = PreviousPivot;
	Out.DesiredOffset = PreviousOffset;
	Out.Distance = Distance;
	Out.HoldSeconds = HoldRemaining;
	return true;
}

bool FDreamCameraClearanceState::Seed(const FDreamCameraClearanceHistory& History)
{
	if (History.Pivot.ContainsNaN() || History.DesiredOffset.ContainsNaN() ||
		History.DesiredOffset.IsNearlyZero() || !FMath::IsFinite(History.Distance) ||
		History.Distance < 0.f || !FMath::IsFinite(History.HoldSeconds) || History.HoldSeconds < 0.f)
	{
		return false;
	}
	PreviousPivot = History.Pivot;
	PreviousOffset = History.DesiredOffset;
	Distance = FMath::Min(History.Distance, float(PreviousOffset.Size()));
	HoldRemaining = History.HoldSeconds;
	bInitialized = true;
	return true;
}

FDreamCameraClearanceResult FDreamCameraClearanceState::Solve(
	const FVector& Origin, const FVector& Desired, const FVector& Velocity, float DeltaSeconds,
	bool bCut, const FDreamCameraCollisionSettings& Settings,
	TFunctionRef<float(const FVector&, const FVector&, float)> Sweep)
{
	FDreamCameraClearanceResult Result;
	if (Origin.ContainsNaN() || Desired.ContainsNaN() || Origin == Desired)
	{
		Reset();
		Result.Location = Origin.ContainsNaN() ? FVector::ZeroVector : Origin;
		return Result;
	}

	const FVector Offset = Desired - Origin;
	const float Reach = static_cast<float>(Offset.Size());
	const float Radius = FMath::Max(0.f, Settings.Radius);
	const float Padding = FMath::Max(0.f, Settings.Padding);
	auto Measure = [&](const FVector& Start, const FVector& End)
	{
		const float Hit = Sweep(Start, End, Radius);
		if (!FMath::IsFinite(Hit))
		{
			return 0.f;
		}
		return Hit < 0.f ? Reach : FMath::Clamp(Hit - Padding, 0.f, Reach);
	};

	const bool bDiscontinuous = bCut || !bInitialized || !FMath::IsFinite(DeltaSeconds)
		|| DeltaSeconds < 0.f || DeltaSeconds > Settings.CutAfterSeconds
		|| FVector::DistSquared(PreviousPivot, Origin) > FMath::Square(Settings.TeleportDistance);
	Result.Clear = Measure(Origin, Desired);
	Result.Limit = Result.Clear;
	if (!bDiscontinuous && Settings.bPredict && DeltaSeconds > UE_SMALL_NUMBER)
	{
		Result.Limit = DreamCamera::Clearance::Forecast(Settings, Origin, Offset,
			(Origin - PreviousPivot) / DeltaSeconds, (Offset - PreviousOffset) / DeltaSeconds,
			Reach, Result.Clear, Measure);
	}
	// Do not apply collision recovery to a deliberate zoom on an open ray.
	// Test the previous uncompressed offset before replacing it.
	const bool bFreeZoom = Settings.bFollowFreeZoom && HoldRemaining <= 0.f &&
		Result.Limit >= Reach && Distance >= static_cast<float>(PreviousOffset.Size()) - .001f;
	PreviousPivot = Origin;
	PreviousOffset = Offset;
	bInitialized = true;

	const float HoldBelow = Reach - FMath::Max(0.f, Settings.HoldThreshold);
	if (bDiscontinuous || bFreeZoom || Distance <= 0.f)
	{
		Distance = Result.Clear;
		HoldRemaining = 0.f;
	}
	else if (Distance - Result.Limit > 0.01f)
	{
		const float Step = FMath::Max(0.f, Settings.RetractSpeed) * DeltaSeconds;
		Distance = FMath::Max(Distance - Step, Result.Limit);
		if (Result.Limit < HoldBelow)
		{
			HoldRemaining = FMath::Max(0.f, Settings.RetractionHold);
		}
	}
	else
	{
		HoldRemaining = FMath::Max(0.f, HoldRemaining - DeltaSeconds);
		if (HoldRemaining == 0.f)
		{
			const float Rate = Distance < Reach - Settings.SettleDistance
				? Settings.RecoveryRate : Settings.SettleRate;
			const float Weight = 1.f - FMath::Exp(-DeltaSeconds * FMath::Max(0.f, Rate));
			const float Ceiling = Distance + FMath::Max(0.f, Settings.ExtendSpeed) * DeltaSeconds;
			Distance = FMath::Min(Ceiling, FMath::Lerp(Distance, Result.Limit, Weight));
		}
	}

	// Repeated contacts renew the delay even when the obstruction depth stays constant.
	if (!bDiscontinuous && Result.Clear < HoldBelow)
	{
		HoldRemaining = FMath::Max(HoldRemaining,
			DreamCamera::Clearance::ContactHold(Settings, Velocity, Offset));
	}

	// Enforce the measured bound after filtering, including on a paused frame or a cut.
	Distance = FMath::Min(Distance, Result.Clear);
	if (Result.Clear >= Reach && Distance > Reach - 0.02f)
	{
		Distance = Reach;
	}
	Result.bBlocked = Result.Clear < Reach - 0.01f;
	Result.Distance = Distance;
	Result.Location = Distance >= Reach ? Desired : Origin + Offset.GetSafeNormal() * Distance;
	return Result;
}
