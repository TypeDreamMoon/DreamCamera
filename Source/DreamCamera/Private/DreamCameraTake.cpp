#include "DreamCameraTake.h"

#include "UObject/StrongObjectPtr.h"

namespace DreamCameraTake
{
	static const FDreamCameraPose& Pose(const FDreamCameraTakeFrame& Frame, bool bVisual)
	{
		return bVisual ? Frame.Result.Visual : Frame.Result.Gameplay;
	}

	static bool IsUsable(const FDreamCameraResult& Result)
	{
		return Result.bValid && Result.Frame >= 0 && Result.Gameplay.IsFinite() && Result.Visual.IsFinite() &&
			FMath::IsFinite(Result.ArmLength) && FMath::IsFinite(Result.Clearance) &&
			FMath::IsFinite(Result.PredictedLimit) && FMath::IsFinite(Result.BlendAlpha);
	}

	static bool Compare(const FDreamCameraResult& Actual, const FDreamCameraResult& Expected,
		FDreamCameraReplayReport& Report)
	{
		if (!IsUsable(Actual))
		{
			return false;
		}
		auto Distance = [&](double Delta)
		{
			Report.MaxDistanceCm = FMath::Max(Report.MaxDistanceCm, FMath::Abs(Delta));
		};
		auto Angle = [&](double Delta)
		{
			Report.MaxAngleDegrees = FMath::Max(Report.MaxAngleDegrees, FMath::Abs(Delta));
		};
		auto ComparePose = [&](const FDreamCameraPose& A, const FDreamCameraPose& B)
		{
			Distance(FVector::Dist(A.Location, B.Location));
			Distance(FVector::Dist(A.Pivot, B.Pivot));
			Distance(A.FocusDistance - B.FocusDistance);
			Angle(FMath::RadiansToDegrees(A.Rotation.Quaternion().AngularDistance(B.Rotation.Quaternion())));
			Angle(A.FieldOfView - B.FieldOfView);
		};
		ComparePose(Actual.Gameplay, Expected.Gameplay);
		ComparePose(Actual.Visual, Expected.Visual);
		Distance(Actual.ArmLength - Expected.ArmLength);
		Distance(Actual.Clearance - Expected.Clearance);
		Distance(Actual.PredictedLimit - Expected.PredictedLimit);
		Report.MaxBlendError = FMath::Max(Report.MaxBlendError, FMath::Abs(Actual.BlendAlpha - Expected.BlendAlpha));
		// EvaluationMicros is wall-clock instrumentation, not part of the simulated view.
		return Report.MaxDistanceCm <= .001 && Report.MaxAngleDegrees <= .001 && Report.MaxBlendError <= 1.e-5f &&
			Actual.Frame == Expected.Frame && Actual.bCut == Expected.bCut && Actual.bBlocked == Expected.bBlocked &&
			Actual.MainRig == Expected.MainRig && Actual.PreviousRig == Expected.PreviousRig &&
			Actual.TraceCount == Expected.TraceCount && Actual.ControlRotation == Expected.ControlRotation &&
			Actual.AimRotation == Expected.AimRotation;
	}
}

bool UDreamCameraTake::Configure(int32 MaxFrames, float FixedStepSeconds)
{
	if (bVerifying || !Frames.IsEmpty() || MaxFrames <= 0 || !FMath::IsFinite(FixedStepSeconds) || FixedStepSeconds < 0.f)
	{
		return false;
	}
	Limit = MaxFrames;
	FixedStep = FixedStepSeconds;
	return true;
}

bool UDreamCameraTake::Capture(UDreamCameraComponent* Observer)
{
	if (bVerifying || !IsValid(Observer) || Frames.Num() >= Limit || (!Frames.IsEmpty() && Source.Get() != Observer))
	{
		return false;
	}
	const auto Result = Observer->GetLastResult();
	if (!DreamCameraTake::IsUsable(Result) || (!Frames.IsEmpty() && Result.Frame - 1 != Frames.Last().Result.Frame))
	{
		return false;
	}
	auto Context = Observer->GetLastContext();
	if (!Context.IsValid() || Context.Frame != Result.Frame ||
		(FixedStep > 0.f && !FMath::IsNearlyEqual(Context.DeltaSeconds, FixedStep, FixedStep * 1.e-6f)))
	{
		return false;
	}
	auto Sweeps = Observer->GetLastSweeps();
	if (Sweeps.Num() != Result.TraceCount)
	{
		return false;
	}
	for (const auto& Sweep : Sweeps)
	{
		if (Sweep.From.ContainsNaN() || Sweep.To.ContainsNaN() || !FMath::IsFinite(Sweep.Radius) ||
			Sweep.Radius < 0.f || !FMath::IsFinite(Sweep.Distance))
		{
			return false;
		}
	}
	Source = Observer;
	auto& Frame = Frames.AddDefaulted_GetRef();
	Frame.Context = MoveTemp(Context);
	Frame.Result = Result;
	Frame.Sweeps = MoveTemp(Sweeps);
	return true;
}

bool UDreamCameraTake::GetFrame(int32 Index, FDreamCameraTakeFrame& OutFrame) const
{
	if (!Frames.IsValidIndex(Index))
	{
		OutFrame = FDreamCameraTakeFrame{};
		return false;
	}
	OutFrame = Frames[Index];
	return true;
}

bool UDreamCameraTake::SamplePose(double Index, bool bVisual, FDreamCameraPose& OutPose) const
{
	if (!FMath::IsFinite(Index) || Index < 0. || Index > Frames.Num() - 1)
	{
		OutPose = FDreamCameraPose{};
		return false;
	}
	const int32 Lower = FMath::FloorToInt(Index);
	const double Alpha = Index - Lower;
	OutPose = DreamCameraTake::Pose(Frames[Lower], bVisual);
	if (Alpha > 0. && !Frames[Lower + 1].Result.bCut)
	{
		const auto& Next = DreamCameraTake::Pose(Frames[Lower + 1], bVisual);
		OutPose.Location = FMath::Lerp(OutPose.Location, Next.Location, Alpha);
		OutPose.Pivot = FMath::Lerp(OutPose.Pivot, Next.Pivot, Alpha);
		OutPose.Rotation = FQuat::Slerp(OutPose.Rotation.Quaternion(), Next.Rotation.Quaternion(), Alpha).Rotator();
		OutPose.FieldOfView = FMath::Lerp(OutPose.FieldOfView, Next.FieldOfView, static_cast<float>(Alpha));
		OutPose.FocusDistance = FMath::Lerp(OutPose.FocusDistance, Next.FocusDistance, static_cast<float>(Alpha));
	}
	return true;
}

void UDreamCameraTake::GetTrajectory(bool bVisual, TArray<FVector>& Locations, TArray<int32>& SegmentStarts) const
{
	Locations.Reset(Frames.Num());
	SegmentStarts.Reset();
	for (const auto& Frame : Frames)
	{
		if (Locations.IsEmpty() || Frame.Result.bCut)
		{
			SegmentStarts.Add(Locations.Num());
		}
		Locations.Add(DreamCameraTake::Pose(Frame, bVisual).Location);
	}
}

bool UDreamCameraTake::VerifyReplay(UDreamCameraComponent* Observer, FDreamCameraReplayReport& Report)
{
	Report = FDreamCameraReplayReport{};
	if (bVerifying || Frames.IsEmpty() || !IsValid(Observer) || Observer == Source.Get() ||
		Observer->GetLastResult().Frame >= Frames[0].Context.Frame)
	{
		Report.Error = TEXT("Use a non-empty take and a separate observer positioned before its first frame.");
		return false;
	}
	TGuardValue<bool> Guard(bVerifying, true);
	TStrongObjectPtr<UDreamCameraSnapshot> Snapshot(Observer->CaptureSnapshot());
	if (!Snapshot.IsValid())
	{
		Report.Error = TEXT("Could not capture the replay observer's initial state.");
		return false;
	}
	for (const auto& Frame : Frames)
	{
		const auto Result = Observer->ReplayCamera(Frame.Context, Frame.Sweeps);
		if (!Result.bValid || !DreamCameraTake::Compare(Result, Frame.Result, Report))
		{
			Report.FailedFrame = Frame.Context.Frame;
			Report.Error = Result.bValid ? TEXT("Camera result differs.") : TEXT("Replay rejected the frame or sweep stream.");
			break;
		}
		++Report.MatchedFrames;
	}
	if (!IsValid(Observer) || !Observer->RestoreSnapshot(Snapshot.Get()))
	{
		Report.Error = TEXT("Failed to restore the replay observer.");
		return false;
	}
	return Report.MatchedFrames == Frames.Num();
}

void UDreamCameraTake::Clear()
{
	if (!bVerifying)
	{
		Frames.Empty();
		Source.Reset();
	}
}
