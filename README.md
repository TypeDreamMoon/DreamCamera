# DreamCamera

A camera plugin for Unreal Engine 5.8. Each observer owns its own evaluation history, even when several observers use the same rig. Build a camera from inline nodes, change shots with interruptible transitions and evaluate the same frame without advancing time twice.

## Design

- Supply a subject, control and aim directions, a time sample and optional named values. Actor classes and input systems stay with the application.
- Keep the rig's authored data separate from the runtime instances.
- Use independent base, main, global and visual passes. Measure the gameplay view before adding visual motion.
- Keep the collision callback separate from deterministic pose evaluation. A recorded query stream can replace scene queries during replay.

The runtime requires only Core, CoreUObject and Engine. Blueprint reflection is the public scripting boundary. No camera plugin or scripting runtime is required.

## Installation

Clone this repository into your project's `Plugins/DreamCamera` directory, enable `DreamCamera` in the project descriptor, and add `DreamCamera` to the dependencies of your consuming module. Regenerate project files and build your editor target. Run the `DreamCamera.` automation group in a development editor.

Work in progress. The API is subject to revision.
