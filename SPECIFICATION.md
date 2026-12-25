# BetterBlinkers technical specification

## Behaviour

Restore short-range surface illumination from indicators, hazards and reverse lights on every vehicle handled by the game?s car light renderer, including the local car, remote players, Drivatars and traffic. Drive each beam from the native lamp intensity and pose. A remote or AI lamp must be active in the local renderer for its beam to appear. Use the existing lamp colour. Leave existing beam records in place.

Aim front and rear indicators away from the car?s centreline and lower both cones toward the road next to the bumper. Aim reverse lights down behind the car. Side repeaters use shorter, dimmer cones. Use native side emitters where present. For mesh-only fender and mirror markers, use verified marker centres matched to a front indicator locator in `src/repeater_locations.inc`. The table stores quantized coordinates from stock vehicle geometry. A mesh-only marker without a matching entry requires additional coordinate data. Clear supplemental projections during the native off phase and on signal cancellation.

Play an indicator click on the visible pulse edges from supported cockpit cameras. Chase, bumper, replay and Photo Mode remain quiet. Both sides of the hazards produce one tick per edge. Stop and reset playback on car replacement or signal cancellation.

## Sound selection

Offer six profiles built from licensed indicator recordings. Trim, normalize and filter recorded clicks as needed, and retain source credits. AUTO selects a profile using the owned car's make and year, with a year-based fallback. Players can force any profile for every car and set cockpit volume in the platform's mod menu. Persist those settings locally.

## Integration

- Target FH2 build 1.0.0.64 on Azimuth and FH2 Mod Platform 2.9.10 or later. Require Extra Options with Turn Signals and Hazard Lights enabled. Use its controls and the game's existing render state.
- Read the local driver's transient Extra Options flags at the player update for cockpit audio. Follow native per-lamp intensity for visual timing across vehicles. See [VirtualDashboard's signal notes](https://github.com/suderek22/FH2_VirtualDashboard#how-the-turn-signals-are-read-for-modders).
- Attach private projected light presets on the renderer's light update path. Match the verified game bytes before hooking and release native lights with the owning signal. Do not edit base game assets or shared presets.
- Use the platform's GitHub release checks. Keep machine paths, credentials, downloaded originals and test DLLs local. Apply the project's regular author and branch conventions.

## Playable test

Test an owned car with front, side and rear signals against a wall at night. Check left, right, hazards, cancellation and a car change. Compare cockpit and chase audio, verify manual profile and volume, and repeat with a car that lacks side indicators. Check reverse engagement and cancellation. Check steering and motion while following signalling traffic, Drivatars and another player. Compare Kia click volume to the other profiles.
