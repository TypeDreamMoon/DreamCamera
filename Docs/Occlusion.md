# Foreground occlusion

`UDreamCameraOcclusion` makes selected mesh slots less visible for one local observer. A collision sweep still controls the camera's physical position. The application chooses which objects may fade and supplies a ready material that implements the effect. The plugin neither loads assets nor performs visibility queries.

## Single-observer integration

Keep a `UPROPERTY(Transient) TObjectPtr<UDreamCameraOcclusion>` on the observer. Create the helper once, feed it the complete selection every frame on the game thread and call `Restore()` before disabling the feature, changing observers, unregistering managed meshes or ending play. In Blueprint use **Construct Object from Class** and **Update Occlusion** with the same lifetime.

```cpp
#include "DreamCameraOcclusion.h"

// Once per observer
Occlusion = NewObject<UDreamCameraOcclusion>(this);
FDreamCameraOcclusionSettings Settings;
Settings.CoverageParameter = TEXT("CameraCoverage");
Settings.ColorSources = { TEXT("BaseTint"), TEXT("SurfaceColor") };
Settings.ColorParameter = TEXT("FadeTint");
Settings.ScalarParameters = { TEXT("Roughness") };

// Each frame, including frames with no targets
Occlusion->Update(GetWorld(), SelectedMeshes, ReadyMaterial, DeltaSeconds, Settings);
const float LowestCoverage = Occlusion->GetCoverage();
const int32 AffectedSlots = Occlusion->GetAffectedSlotCount();

// When detaching
Occlusion->Restore();
```

The material needs a scalar parameter with the configured name. One represents fully visible. A material can use the value for masked dithering or another authored effect. The helper checks for that parameter and material readiness. Warm the required permutations in the host before play. A dynamic template contributes its parameter overrides to each new private instance.

The first available vector in `ColorSources` supplies the optional tint. Scalars transfer by name and cannot replace the coverage value. Transfer occurs when acquiring a slot. Call `Restore()` and resubmit the selection to apply new mappings to an existing fade.

## Ownership and recovery

- Supplying an empty array allows the hold and recovery to finish. The default fade approaches 0.025 at 12 coverage units per second. The last hit holds for 85 ms, then recovery runs at 4.8 units per second. Zero rates snap on the next positive time step.
- Every selected component must be visible, registered and in the supplied world. Translucent source materials, instances owned by another occlusion helper and instanced batches with anything other than one instance are skipped.
- A world with multiple local players disables fading and releases active overrides. Material replacement affects the whole component, including other views. Applications using additional cameras in a single-player world must choose one observer or disable the helper.
- Each slot preserves the original explicit override, including a null override for inherited materials. Restoration checks that the slot still holds the exact private instance. Another writer takes precedence for the rest of the current selection. Destroyed, unregistered and detached meshes are never written back. Restore before a temporary unregister if the same component will be reused.
- The lowest active coverage defaults to one. The count reports affected material slots, including those still recovering. Neither metric measures pixels.

## Replay

For offline analysis, retain one `FDreamCameraOcclusionState` per stable slot identifier. Call `Step(bOccluding, DeltaSeconds, Settings)` on each recorded sample, including misses. A copy preserves the remaining hold. Reset the state when the observer releases the slot. This replay needs no world, collision scene or materials.

Run `DreamCamera.Occlusion.` for timing, checkpoint replay and material ownership checks. The ownership test uses temporary components and an engine primitive. It checks parameter values and slot identity. The authored shader's appearance requires a rendered scene.
