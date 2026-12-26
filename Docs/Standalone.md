# Validate DreamCamera in a standalone project

[Standalone.ps1](../Tools/Standalone.ps1) creates a small Win64 C++ host outside the plugin checkout. It enables DreamCamera, turns off default engine plugins and explicitly disables GameplayCameras, Angelscript and their camera and scripting integrations. The generated project uses the engine's Entry map and builds the rig in memory.

## Prerequisites

Use PowerShell 7.2 or newer with a Win64 development toolchain and a prebuilt Unreal Engine 5.8 installation. The script expects the bundled .NET 10 SDK, UnrealBuildTool, AutomationTool, editor and game build prerequisites. UBT runs with `-NoEngineChanges`. Engine setup and engine compilation are separate from these steps.

Start `pwsh -NoProfile` at the plugin root. Supply the engine installation directory containing `Engine` and a **new absolute directory** outside repositories, projects, engine directories and junctions. Keep the workspace path short enough for Windows compiler intermediates. Do not run concurrent phases against one workspace.

```powershell
$ErrorActionPreference = 'Stop'
$options = @{
    EngineRoot = 'D:\UE 5.8'
    Work = 'D:\Camera Check'
    Jobs = 4
}
foreach ($phase in 'Prepare','Build','Test','Package','Smoke') {
    & ./Tools/Standalone.ps1 @options -Phase $phase
}
```

## Phases and evidence

| Phase | Work and required evidence |
| --- | --- |
| Prepare | Generate `DreamCameraHost.uproject`, native targets, module and config. Copy the plugin descriptor and source, plus any Content, Resources, Config and Shaders folders. No existing plugin binaries or intermediate files are imported. |
| Build | Compile `DreamCameraHostEditor` in Development. `Jobs` sets the UBT parallel action limit for editor and game builds. |
| Test | Run `DreamCamera.` under the unattended editor with NullRHI. Require a nonempty automation report, successful test states and no unfinished cases. Inspect `Automation/index.json` and `Runtime.log`. |
| Package | Compile the Development game, then use UAT BuildCookRun to cook Entry, stage and package with Pak and IoStore. The game executable is under `Stage/Windows/DreamCameraHost/Binaries/Win64`. |
| Smoke | Launch the last successful package with `-nullrhi -unattended -DreamCameraSmoke`. Check the cooked map and the enabled plugin set. Require a successful process exit and a fresh `DreamCameraHost PASS cooked=1 rig=Follow` line in `Runtime.log`. |

On Entry load the game registers a camera component, creates a pivot, boom and lens, and evaluates frame 1 at 60 Hz. With a subject at (100, 20, 10) cm, the expected third-person eye is (−180, 35, 95) cm at 73° horizontal FOV. Collision is disabled for this fixed numerical check. The smoke test covers cooked component and rig execution. Rendering, scene queries and authored map content require separate checks.

The generated host sets `bUseZenStore=False` and passes `-SkipZenStore` to the cooker. Cooked files are kept on disk so staging does not depend on a shared Zen project remaining available. This setting applies only to the generated host. The final package still uses Pak and IoStore. Each phase writes a separate process log for each executable or managed tool under its evidence directory.

Every run after Prepare prints a new directory under `Work/Evidence`. To rerun a phase, reuse the same options and change `-Phase`. Prepare compares SHA-256 fingerprints in `.dreamcamera-host.json` and updates changed inputs. A changed snapshot requires Build again, and Smoke requires a package for that snapshot. Use a fresh workspace if an input was removed or renamed, or if a managed copy was locally edited. Previous evidence stays in place. The tooling performs no repository operations or cleanup.
