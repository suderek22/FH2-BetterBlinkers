# BetterBlinkers technical specification

## Behaviour

Restore short-range road and surface illumination from the front, side and rear indicators on the local driven car. Hazard lights use the same path for both sides. Take the position, orientation, colour and pulse from the car's existing signal emitters. Give front and rear lamps short, soft cones aimed outward by 25 degrees from the factory direction. Clear supplemental projections during the native off phase and on signal cancellation. Angle the side repeaters outward and down, with less than half the reach and about a quarter of the colour gain of the front and rear beams. Preserve the stock lenses and signal timing. Use the 2004 Civic Type-R's fender marker mesh centres when its side repeaters have no projected-light locators. Other cars with mesh-only repeaters need verified marker positions. Skip existing beam records.

Play an indicator click on the visible pulse edges from supported cockpit cameras. Chase, bumper, replay and Photo Mode remain quiet. Both sides of the hazards produce one tick per edge. Stop and reset playback on car replacement or signal cancellation.

## Sound selection

Offer six profiles built from licensed indicator recordings. Trim, normalize and filter recorded clicks as needed, and retain source credits. AUTO selects a profile using the owned car's make and year, with a year-based fallback. Players can force any profile for every car and set cockpit volume in the platform's mod menu. Persist those settings locally.

## Integration

- Target FH2 build 1.0.0.64 on Azimuth and FH2 Mod Platform 2.9.10 or later. Require Extra Options with Turn Signals and Hazard Lights enabled. Use its controls and the game's existing render state.
- Read the local driver's transient Extra Options flags at the player update and follow the native per-lamp intensity for pulse timing. See [VirtualDashboard's signal notes](https://github.com/suderek22/FH2_VirtualDashboard#how-the-turn-signals-are-read-for-modders).
- Attach private projected light presets on the renderer's light update path. Match the verified game bytes before hooking and release native lights with the owning signal. Do not edit base game assets or shared presets.
- Use the platform's GitHub release checks. Keep machine paths, credentials, downloaded originals and test DLLs local. Apply the project's regular author and branch conventions.

## Playable test

Test an owned car with front, side and rear signals against a wall at night. Check left, right, hazards, cancellation and a car change. Compare cockpit and chase audio, verify manual profile and volume, and repeat with a car that lacks side indicators. Check daylight intensity and several car models before release.
