# Recording and checking a camera take

`UDreamCameraTake` stores one observer's committed samples in memory. Each sample owns a copy of the context, the gameplay and visual results, and the ordered sweep stream. Recording and verification run synchronously on the game thread. The take has no tick, global clock settings or automatic scene capture.

## Capture

In Blueprint use **Construct Object from Class** with **Dream Camera Take** and keep the result in a variable. In C++ include `DreamCameraTake.h` and keep a reflected reference for recordings that span frames.

```cpp
// Once, with Take declared as UPROPERTY() TObjectPtr<UDreamCameraTake>.
Take = NewObject<UDreamCameraTake>(this);
Take->Configure(600, 1.f / 60.f);

// After preparing each input, before submitting the following one.
const FDreamCameraResult View = Camera->EvaluateCamera(Input);
const bool bRecorded = View.bValid && Take->Capture(Camera);
```

Call **Capture** explicitly once after each successful commit. For a host that already evaluates the camera, only add the capture call. The component supplies `GetLastContext()`, `GetLastResult()` and `GetLastSweeps()`. A preview or a repeated evaluation of the same frame cannot substitute a different input for the committed one. A failed evaluation leaves the previous commit available, so always check the returned view before recording.

- The default limit is 3,600 samples. **Configure** accepts a positive capacity on an empty take. At capacity, capture returns false and keeps every existing sample.
- A fixed step of zero accepts the original variable delta, including a paused frame. A positive step accepts relative differences up to one part per million and stores the exact delta. The caller schedules evaluations. A 60 Hz setting does not force the game to run at 60 Hz or fill gaps.
- The first frame can have any nonnegative number. Each subsequent frame must come from the original observer and increment the frame number by one. Duplicates, reversals, skips, invalid input or results, inconsistent frame IDs and invalid sweep data are rejected before appending. If a frame was missed, start a new take or restore the input sequence externally.
- **Clear** releases all samples and detaches the source while keeping the capacity and step. The limit counts samples. Named inputs and query counts determine each sample's memory use.

## Read or scrub

`NumFrames()` counts stored samples. `GetFrame(0, Frame)` copies the first sample even if its original `Frame.Context.Frame` was 500. Use **Sample Pose** to read just a pose in constant time. The index is measured in samples, including for variable-step takes. At index 1.25 the result is a quarter of the way from sample 1 to sample 2. Pass `bVisual = false` for gameplay or true for the final view.

Positions, pivots, FOV and focus interpolate linearly. Rotation follows the shortest quaternion arc. If the next sample starts a cut, the previous pose holds up to the boundary. This includes zero-duration changes of the active main shot. At the boundary the new pose appears immediately. Non-finite and out-of-range indices return false.

**Get Trajectory** supplies one eye location per sample and an array of segment start indices. A nonempty take starts at index 0. Each subsequent cut starts a new segment. Skip the line into each start when drawing a path. These read operations only use stored data. Interpolated previews perform no new collision queries and cannot guarantee clearance between samples.

## Verify on a separate observer

Prepare an independent component in the same state as the source immediately before the first recorded frame. For a fresh start, assign the same camera asset on both observers before the first evaluation. For a mid-shot start, reproduce the warm-up, active requests and node settings on the verifier. A component snapshot belongs to its own observer and cannot transfer state from the source.

```cpp
FDreamCameraReplayReport Report;
const bool bMatched = Take->VerifyReplay(Verifier, Report);
```

**Verify Replay** rejects the source itself, an empty take or a verifier already at or beyond the first sample. It checkpoints the verifier and feeds each stored context and sweep stream to `ReplayCamera`. The underlying replay checks query order, count, endpoints and radius, and uses recorded distances without sweeping the current world. A missing or additional query, or an altered segment, fails verification.

Each accepted frame is compared against both recorded poses. The report tracks maximum distance error for eye, pivot, focus and clearance measurements, maximum angle error for orientation and FOV, and maximum blend error. The thresholds are 0.001 cm, 0.001° and 0.00001 respectively. Rig identities, frame number, cut and obstruction flags, query count, control and aim must agree. CPU timing is excluded.

Verification stops at the first failure. `MatchedFrames` counts the successful prefix and `FailedFrame` identifies the original failing frame. A value of −1 indicates success or a session-level error. Check the return value and `Error` to distinguish them. The verifier restores its checkpoint after success and failure. A failed restore is reported explicitly. Keep the verifier and its request owners alive and leave its configuration unchanged throughout verification.

The take cannot reconstruct external world state, mode requests, actor lifetimes or arbitrary callbacks. Use deterministic nodes and directors driven by the captured inputs. Split a take at externally triggered changes that the verifier cannot reproduce. Use pose scrubbing when only the recorded appearance is required. Verification is synchronous and duplicates evaluation state for strict replay, so run long checks outside latency-sensitive gameplay.

The automation group `DreamCamera.Take.` covers capture limits and timing, preview across a cut, recorded sweeps, result divergence and restoration of an already warmed observer.
