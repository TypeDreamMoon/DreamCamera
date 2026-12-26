# Camera transitions

Keep one `FDreamCameraBlendState` per output. Seed it with the current view on creation and reset it on a teleport. Call `Start` once on a shot change, even when the previous shot is still blending. Feed the latest destination to `Step` every frame, including frames between transitions.

```cpp
#include "DreamCameraBlend.h"

FDreamCameraBlendState Blend;
Blend.Reset(CurrentView);

FDreamCameraTransition Change;
Change.Mode = EDreamCameraBlend::Spring;
Change.Duration = 0.35f;
Change.SpringResponse = 7.0f;
Blend.Start(Change);

// In the observer's tick
const FDreamCameraPose View = Blend.Step(LiveDestination, DeltaSeconds);
```

The first step of an unseeded state adopts the target immediately. A zero, negative or nonfinite duration cuts to the next target and clears motion history. During a transition a nonpositive or nonfinite time step holds the preceding output. A frame that reaches or passes the end returns the live target. Outside a transition, `Step` follows the target directly.

## Choosing a path

| Mode | Path |
| --- | --- |
| Linear | Constant weight change when starting at rest. |
| Smooth | Cubic smoothstep with a flat tangent at each end. |
| CubicBezier | Two normalized time and weight handles. The evaluator solves the time coordinate first. |
| Curve | Samples a float curve at 129 equally spaced times from 0 to 1. The endpoint values map to 0 and 1 and weights clamp to that range. Missing, invalid or equal endpoints select Smooth. |
| Spring | A critically damped response with an endpoint correction for finite duration. Increasing `SpringResponse` settles the camera earlier. |
| Inertial | Quintic interpolation with zero endpoint acceleration and a separate quintic decay of outgoing motion. |
| Orbit | Sweeps the camera offset around the moving pivot and interpolates the radius. Opposite directions use a deterministic axis. A vanishing radius falls back to a straight path. |

Rotation uses shortest-arc quaternion interpolation in every mode. Orbit interpolates orientation independently so it preserves authored off-center framing. The rig supplies the desired orientation. Run clearance after blending when the path must avoid geometry.

## Interruption and snapshots

`Start` takes its origin from the last output. By default the transition carries the outgoing linear, angular, pivot and lens velocities. The velocity contribution fades over at most half a second, with a shorter angular window for very fast pans. A moving start eases the clock of Linear, CubicBezier and Curve into the authored timing over the first quarter to avoid a second initial velocity. Disable `bPreserveVelocity` for literal timing or strict adherence to an orbit radius. A carried velocity can move the view past its destination briefly.

`GetAlpha()` returns the path weight before the velocity contribution. It is 1 when idle. Use `IsActive()` for completion since a custom curve may reach 1 early or reverse direction.

Pose evaluation uses elapsed seconds. For an interruption during playback the state estimates velocity over up to 1/480 second using the two latest destination samples. Discontinuous destination changes and differently sampled nonlinear movement can produce different velocities. Treat teleports as cuts.

Start a Curve transition on the game thread. The state stores the numeric samples, so changing the asset later affects future starts. A value copy of the state preserves the origin, motion, samples and clock. Resume with the same subsequent target and time samples to replay a transition.

The `DreamCamera.Blend.` automation group exercises the pose channels, curve snapshots, pivots, moving targets, interruptions, hitches and invalid inputs.
