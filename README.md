# DreamCamera

[中文接入指南](Docs/GettingStarted.zh-CN.md)

A camera plugin for Unreal Engine 5.8. Each observer owns its own evaluation history, even when several observers use the same rig. Build a camera from inline nodes, change shots with interruptible transitions and evaluate the same frame without advancing time twice.

## Design

- Supply a subject, control and aim directions, a time sample and optional named values. Actor classes and input systems stay with the application.
- Keep the rig's authored data separate from the runtime instances.
- Use independent base, main, global and visual passes. Measure the gameplay view before adding visual motion.
- Keep the collision callback separate from deterministic pose evaluation. A recorded query stream can replace scene queries during replay.

The runtime requires only Core, CoreUObject and Engine. Blueprint reflection is the public scripting boundary. No camera plugin or scripting runtime is required.

## Installation

Clone this repository into your project's `Plugins/DreamCamera` directory, enable `DreamCamera` in the project descriptor, and add `DreamCamera` to the dependencies of your consuming module. Regenerate project files and build your editor target. Run the `DreamCamera.` automation group in a development editor.

## Start in Blueprint

1. Add a **Dream Camera Component** and a regular camera to an actor.
2. On begin play use **Create Camera Preset** → **Shoulder** → **Set Camera Asset**. First Person, Top Down, Vehicle and Orbit Target are also available.
3. After movement, fill a Dream Camera Context with the subject position, control rotation, time step and an increasing frame number. Mark the first sample and any teleport as a cut.
4. Call **Evaluate Camera** once. When the result is valid, call **Apply to Camera** on the intended lens. Disable any other system driving that lens.

## Start in C++

```cpp
#include "DreamCameraComponent.h"
#include "DreamCameraPresets.h"

// Once, using a component held by the subject or viewer:
Observer->SetCameraAsset(UDreamCameraPresets::CreatePreset(
    Observer, EDreamCameraPreset::Shoulder));

// Per frame:
FDreamCameraContext Input;
Input.Frame = FrameNumber;
Input.DeltaSeconds = DeltaSeconds;
Input.Origin = Subject->GetActorLocation();
Input.ControlRotation = Viewer->GetControlRotation();
Input.AimRotation = Input.ControlRotation;
Input.Velocity = Subject->GetVelocity();
Input.bCut = bTeleported;
const FDreamCameraResult View = Observer->EvaluateCamera(Input);
if (View.bValid)
{
    Observer->ApplyToCamera(Lens);
}
```

## Guides

- [Runtime, camera ownership and pipeline](Docs/Runtime.md)
- [Nodes and five example rigs](Docs/Nodes.md)
- [Blending and interrupting shots](Docs/Blending.md)
- [Predictive collision and release](Docs/Clearance.md)
- [Opt-in occlusion](Docs/Occlusion.md)
- [Recording and replay](Docs/Recording.md)
- [Build, test and smoke-test a packaged program](Docs/Standalone.md)

## Compatibility

Tested on Windows with Unreal Engine 5.8.4. The standalone host exercises the runtime in an editor and a cooked Development executable, with Gameplay Cameras and scripting plugins disabled. The runtime uses standard Unreal reflection for callable functions, Blueprint overrides and reflected script integrations. World sweeps and material management run on the game thread.

This is a beta API. Keep development snapshots in source control and verify a target platform before shipping.
