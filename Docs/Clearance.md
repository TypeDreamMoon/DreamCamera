# Camera clearance

Call `FDreamCameraClearanceState::Solve` once per observer after composing the intended view. Keep the state between frames. All positions are in world centimetres, velocity is in cm/s, and delta time is in seconds.

```cpp
#include "DreamCameraClearance.h"

// Store these per observer.
FDreamCameraClearanceState Clearance;
FDreamCameraCollisionSettings Settings;

// Supply a live sweep or consume the recorded distances for this frame.
const FDreamCameraClearanceResult View = Clearance.Solve(
    Pivot, DesiredEye, SubjectVelocity, DeltaSeconds, bCut, Settings, Sweep);
```

The synchronous callback receives start, end and sphere radius. Return the distance travelled by the probe centre before contact, a negative value for a miss, or zero for initial overlap. Apply any actor exclusions in the callback. The solver subtracts padding once. A callback reporting initial overlap collapses the camera to the pivot. A distance alone cannot determine an escape direction, so keep the pivot outside geometry or resolve penetration in the host before solving.

When changing the desired arm length in a transition, enable `bFollowFreeZoom` to follow an unobstructed zoom directly. The previous arm must be fully extended, the hold timer must be clear and the current and predicted segments must both allow the new length. A recent collision or a predicted obstruction retains rate-limited recovery. The default preserves the ordinary extension limit on every frame. The current ray always has the final say.

In a component result, `ArmLength` is the final eye distance and `Clearance` is the clear length of the last checked segment. A positional modifier can change that segment after the primary solve. `PredictedLimit` always describes the primary ray. With collision disabled the component reports the final arm length as clear.

| Result | Interpretation |
| --- | --- |
| `Clear` | Maximum travel on the actual ray after padding. |
| `Limit` | Distance target including predictive probes. |
| `Distance` | Filtered eye distance. This can exceed the predicted limit while retracting and never exceeds current clearance. |
| `Location` | Eye on the current pivot-to-camera line. |
| `bBlocked` | Actual obstruction. Bridging a gap and anticipating a corner can both shorten the arm without setting this flag. |

## Prediction and recovery

The solver measures pivot translation and changes in the desired arm vector between samples. Fast travel or a camera swing adds up to three probes at 60, 130 and 210 ms. A zero component of `LookAheadSeconds` skips that sample. Predicted pivots with less than 1 cm of clearance are ignored. `bPredict = false` leaves only the current measurement. Coincident endpoints require no query.

Real hits shorten the arm immediately. `RetractSpeed` controls the response to upcoming hits. Repeated contacts delay extension across short gaps. The horizontal component of subject velocity across the view interpolates between the two `GapHoldSeconds` values. `ExtendSpeed` caps the exponential recovery, with a faster settling rate near the requested reach.

## Replay and resets

Copy the whole state for an in-memory checkpoint. Store frame inputs, settings and **all** callback returns in invocation order, including misses. Replay from the checkpoint using the same inputs and matching callback results. Query counts vary with motion, discontinuities and the configured horizons. Validate that the recorded sequence is consumed exactly.

Use `Reset()` or request a cut on a switch to another camera. By default a pivot jump over 145 cm or a time gap over 150 ms also discards motion history. These frames still measure the present ray. Run the `DreamCamera.Clearance.` automation group for high-rate travel, columns, orbit collisions, overlap and reset coverage.
