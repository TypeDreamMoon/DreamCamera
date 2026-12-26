# Built-in camera nodes

Include `DreamCameraNodes.h` in a consuming C++ module. The same node types appear in the inline property picker. Set the rig up once, then supply a fresh subject sample each frame. The evaluator owns separate runtime copies for each observer.

Use world centimetres, seconds, degrees and horizontal field of view. Camera-local X points forward, Y right and Z up. A node reads the current pose and modifies it in place, so order matters.

## Starting rigs

In Blueprint call **Create Camera Preset**, edit the returned asset's inline nodes if needed, then pass the asset to **Set Camera Asset**. Each call creates a separate transient asset. Keep a reflected reference while editing it. Changes to an asset after assignment may require reassigning it to rebuild the observer's runtime copies.

```cpp
#include "DreamCameraComponent.h"
#include "DreamCameraPresets.h"
#include "DreamCameraRig.h"

void SetUpShoulder(UDreamCameraComponent* Camera)
{
	auto* Asset = UDreamCameraPresets::CreatePreset(Camera, EDreamCameraPreset::Shoulder);
	Camera->SetCameraAsset(Asset);
}
```

Every preset accepts the optional **FOV** scalar in degrees. Presets with a boom also accept **ArmLength** in cm. Speed Response applies after both overrides. FirstPerson and TopDown start with collision disabled. The other presets enable it.

| Shot | Order and suggested settings |
| --- | --- |
| First person | Pivot with the eye in Origin and Offset = (0, 0, 0) → Set Field of View at 90°. Use Control for the viewer's orientation or Aim for a sight-aligned view. |
| Shoulder | Pivot at Offset = (0, 0, 80) → Boom with Length = 300 and SocketOffset = (0, 35, 10) → Set Field of View at 80°. Negate the socket Y for the opposite shoulder. |
| Elevated follow | Pivot with RotationSource = Fixed and RotationOffset = (Pitch −65°, Yaw 45°, Roll 0°) → Damping → Boom with Length = 1200. Pitch −90° gives an overhead perspective. |
| Vehicle | Pivot with RotationSource = Facing and RotationOffset.Pitch = −12° → Velocity Lead with LeadSeconds = 0.12 and MaxDistance = 180 → Damping → Boom with Length = 550 → Set Field of View at 78° → Speed Response. |
| Target orbit | Pivot with bUseTarget on and Offset = (0, 0, 0) → Boom with Length = 400 → Set Field of View at 60° → Look At with bSetFocusDistance on. ControlRotation steers the orbit. |

For a subject-centered lock-on, add Look At after the Shoulder preset's lens, set ScreenPoint = (0.65, 0.42) and DeadZone = (0.06, 0.04), supply a world point in Target and set bHasTarget. Put Recenter before Boom to orbit around the pivot. A later blend, collision adjustment or visual layer can still affect final screen coordinates.

## Position and lens

- **Pivot** sets Pivot and Location to Origin plus a world-space Offset. Enable bUseTarget to substitute Target while bHasTarget is true. RotationSource selects ControlRotation, Facing, AimRotation, the incoming pose rotation or identity (Fixed). RotationOffset composes in that frame.
- **Offset** translates Location in camera space by default. Turn off bLocalSpace for world axes. Enable bMovePivot to retain an offset when a later Boom rebuilds Location.
- **Boom** starts from Pivot every evaluation. It subtracts Length along the view direction and applies the local SocketOffset. LengthScalar can override the length in cm. Negative lengths clamp to zero. The collision pass operates separately.
- **Set Field of View** reads FOVScalar if provided and otherwise uses FieldOfView. The horizontal angle clamps to 1–175°.
- **Velocity Lead** advances both Location and Pivot by velocity times LeadSeconds. Enable bUseAcceleration to add half the acceleration times the square of the prediction interval. By default the prediction is projected onto the plane perpendicular to Up, then limited by MaxDistance.
- **Speed Response** samples two optional float curves in cm/s. FOVDelta adds degrees. Pullback adds backward travel in cm. An empty curve contributes zero. For a vehicle, try speed keys at 0, 1200 and 3000 with FOVDelta values 0, 3 and 10 and Pullback values 0, 15 and 60. The speed is planar unless bPlanar is off. Supply a fresh baseline lens and eye before each sample.

## Framing

Look At assumes symmetric perspective and a width-to-height AspectRatio. Use the active view rectangle's aspect and effective horizontal FOV. Normalized (0, 0) is the top left and (1, 1) is the bottom right. DeadZone gives half the allowed width and height. The allowed box is clipped to the viewport.

A target inside the box leaves rotation alone. Outside the box the nearest point on its edge becomes the desired projection. Targets behind the eye acquire ScreenPoint directly. Missing or coincident targets leave the entire pose alone. Weight blends from the incoming orientation to the solved orientation along a shortest quaternion arc. At full weight the target projects to the desired coordinates. The solve uses Up to establish a centered frame before applying the off-axis aim, which can introduce roll. At a pole it uses the incoming camera right axis. Set bSetFocusDistance to record positive forward depth in cm, including when the target is already in the box.

## Motion and handoff

**Damping** smooths Location, Pivot, Rotation and FieldOfView. PositionHalfLife applies to both Location and Pivot unless bDampPivot is off. RotationHalfLife uses shortest-arc quaternion interpolation. Each positive half-life removes half the remaining error in that many seconds for a fixed destination. Zero passes the input through. The first sample and a cut initialize directly from the current pose. Place Damping before Boom to maintain a fixed orbit radius or after Boom to smooth eye travel.

**Recenter** applies a yaw correction around Up to each fresh input pose. After IdleDelay it follows Facing, or planar Velocity when bUseVelocity is on. MinSpeed gates new corrections. Below that threshold the current correction holds. MaxDegreesPerSecond caps the angular rate. StrengthScalar multiplies the rate over [0, 1]. A cut, manual input, the idle delay or zero strength clears the correction immediately. The node never writes control or aim. If manual input must take over from the exact corrected orientation, seed the host's next view input from the last gameplay orientation before reporting bManualLook. A stale uncorrected input can cause a visible jump on takeover.

**Noise** offsets the current view locally with six deterministic noise channels. Set TranslationAmplitude in cm and RotationAmplitude in degrees. Frequency controls phase progression and Seed varies the channels. Drive AmplitudeScalar with a nonnegative envelope for impacts. An absent scalar defaults to a multiplier of one, so send zero at rest for a triggered effect. Use the visual layer to keep shake out of the gameplay view. Translation after collision can cross nearby geometry, so favor angular noise in tight spaces.

Damping, Recenter and Noise keep history in private reflected properties. A duplicate continues from that history. ResetState clears it for a fresh run. Keep runtime instances transient and leave authored node templates untouched. Use a separate runtime instance per observer and advance each node once per frame.

## Verification

The development editor automation group **DreamCamera.Nodes.** covers Rig, Motion, Composition, Damping, Recenter and Noise. It checks projection across aspect ratios, shortest-arc filtering, cuts, copied history, variable step sizes, alternate up axes and input overrides. **DreamCamera.Presets.** checks all five presets through a component with scene queries disabled, including isolation between two edited copies. Scene obstruction and final rendered framing require a host-level check.
