# Camera runtime

## Data flow

Prepare one FDreamCameraContext per observer. Use world centimetres, seconds, degrees, +X forward, +Y right and +Z up. Supply the view aspect ratio. The application owns player input, chosen targets, arbitrary scalar/vector parameters and gameplay-specific world queries.

An observer is an explicitly stepped UDreamCameraComponent. It has no automatic tick. Evaluate on the game thread after the subject has moved, then commit the visual result in exactly one place. Use GetLastResult for other readers. Never feed a cosmetic rotation back into movement. The component does not call SetControlRotation, change a pawn or hide objects.

| Step | Responsibility |
|---|---|
| PreDirector, PostDirector | Run extensions around selection. The director returns a rig key. |
| Base | Apply the persistent foundation and any additional base contributions. |
| Main | Select one rig, run its nodes, process PreBlend and blend the outgoing view toward its live target. |
| Global | After PostBlend run world-space corrections and composition. |
| Collision | Run PreCollision. Sweep the desired ray. Apply predictive retraction and controlled recovery. Recheck any displaced PostCollision output. |
| Gameplay | Store the unobstructed result, plus the original aim and control values. |
| Visual | Run PreVisual, cosmetic contributions and PostEvaluate. Test positional effects against the trusted anchor before exposing the final view. |

Camera nodes run in authored order and can use Input.Scalar to consume a named float with a fallback. Rigs are referenced by unique non-empty FNames. Include nodes expand sub-rigs per call site. Assigning a graph checks unknown references, cycles, empty slots, a depth budget of 32 and a maximum of 4096 expanded nodes per rig. Author before assignment. Reassign to make structural edits visible. A rejected asset leaves the previous observer intact.

## Activation and ownership

The director supplies the default main choice. A valid explicit main request overrides the director. Higher integer priority wins. Equal priorities prefer the most recent request. Removing a request reveals the next eligible request or the director. The same asset may be used by different observers. Handles are unique in the live process; they are not identifiers for saved games or network traffic.

```cpp
// Observer and Owner must outlive the request.
const auto Inspect = Observer->RequestRig(Owner, TEXT("Inspect"), 30);
Observer->ReplaceRig(Inspect, TEXT("Detail"));
Observer->ReleaseRequest(Inspect);

// Optional envelope on a separately authored noise rig.
const auto Kick = Observer->PlayModifier(Owner, TEXT("Kick"), 0.6f, 0.27f, 0.03f, 0.16f);
Observer->SetRequestWeight(Kick, 0.4f);
Observer->ReleaseOwner(Owner);
```

The observer weakly tracks the owner. A dead owner is pruned at the next new frame. Explicit release removes its layer contribution immediately. A finite modifier duration enables the authored fade-out. Non-main contributions are applied in ascending priority order and mixed with the incoming pose by weight. The main stack is exclusive. An incoming request can interrupt a transition without re-evaluating the outgoing graph. See [Blending](Blending.md).

## Extensions

Use a UDreamCameraExecutor to insert a calculation at a fixed stage or select Named and specify a matching UDreamCameraSlotNode. Lower priority executes first. A write mask defaults to zero. Only authorized channels are applied. Weight controls the result. The slot's default nodes run before additional processors. Replacement requires permission on both the slot and the executor, an enabled extension and at least one known writable field. Put executors in the asset executor list or use RegisterExecutor. Inline executors in a rig or the defaults of a slot are rejected. Replacement skips the default branch, so retain any needed defaults explicitly. The final clearance check still applies.

Implement Evaluate and ResetState as native overrides, Blueprint events or reflected script overrides. BlueprintNativeEvent calls run synchronously. Do not perform external writes inside callbacks. They are computations, including during previews and replay. Use the caller's commit phase for irreversible effects. Store node history in private reflected fields eligible for duplication. Plain unreflected C++ state and properties skipped during duplication do not survive a bookmark. See [Recording](Recording.md).

Use Label and SetNodeEnabled for per-observer diagnostics. With bRecordNodes enabled GetNodeSamples returns timing and layer information. EvaluationMicros is host-side time for one evaluation, including synchronous collision queries, excluding rendering and external application work. Compare like-for-like builds and data. Keep bRecordNodes off unless profiling.

## Cameras and targets

- ApplyToCamera writes a component's location, rotation and FOV. ApplyToView additionally supports positive focus distance without replacing the whole post-process setup.
- ADreamPlayerCameraManager is an optional host for targets implementing IDreamCameraSubject. Return a stable camera asset from DescribeCamera and fill the supplied context. A null return leaves the engine view in use. The manager keeps both observers during transitions, including the outgoing target during a locked blend. It releases retired components after camera update. Evaluation and preview ignore the target and the manager for world sweeps. For custom observers, SetTraceSubject adds a weakly referenced subject to the standard owner filter. Avoid installing another writer on the same view.
- EvaluateWithSweep accepts an application-specific probe callback, including a mock world for tests. Use a context cut after teleportation. If a pivot starts inside geometry, provide an external recovery point.
- [Occlusion](Occlusion.md) is opt-in. Supply eligible foreground meshes to the helper **only for the view that is actually displayed**. Restore before disabling the owner.
- With multiple local players, share definitions but allocate separate observers. A scene material change affects everyone, so the optional helper refuses shared local views.

## Frame contract

Frame numbers increase monotonically per observer. Repeating the last frame through EvaluateCamera returns its cached result. ReplayCamera only accepts a newer frame, even when the expected query stream is empty. An older frame returns an invalid result without advancing state. Use ResetCamera or restore an earlier bookmark to seek. PreviewCamera evaluates on a disposable state copy. Its result must not be committed by another subsystem. ResetCamera clears temporal history; outstanding owner requests remain registered. Setting a valid new asset starts a fresh session and invalidates old bookmarks. Assigning a different asset through the properties panel triggers a rebuild on the next step. Reassign via SetCameraAsset after editing a template in place.

## Taking over an existing view

For a new observer or immediately after ResetCamera, use SeedClearance to carry the previous pivot, uncompressed offset, resolved radial distance and remaining recovery delay from an existing arm. GetClearanceHistory exports these four values after a successful evaluation with collision enabled. Values use world centimetres and seconds. The first accepted sample starts a new recording segment and still sweeps the live scene. If the wall is closer than before, the closer wall wins. An explicit input cut discards the seed.

When porting an existing native camera, InitializeDefaultNode lets the host copy filter state into a named, observer-local default rig node in the same setup window. The callback is synchronous. Do not retain its argument, change graph structure or mutate the component through the callback. This step is useful for nodes whose history has a known equivalent in the old camera. It does not transfer pending requests or replace a snapshot.

## Time and determinism

The runtime works with variable steps or with fixed samples supplied by the host. It does not replace the game clock. World-dependent traces are not intrinsically deterministic. Record the accepted input and ordered probe results for strict verification.
