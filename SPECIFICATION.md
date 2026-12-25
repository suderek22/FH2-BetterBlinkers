# BetterBlinkers technical specification

## Current baseline

The current release is **1.0.0**. Gameplay testing confirmed the 0.1.5 fix for the BMW Z4 and Tesla Model S before the release build. Commit `f885ac9` is the 0.1.3 runtime baseline. Azimuth logs confirmed that the DLL registered, enabled all four hooks and attached a projection. Full in-game coverage across vehicles is still open. The 2004 Civic Type-R is the known working side-repeater reference from the 0.1.2 gameplay test.

BetterBlinkers adds short-range surface light from active indicators, hazards and reverse lamps. The renderer path covers the local car and vehicles rendered as remote players, Drivatars and traffic. Their lamp state must reach the local renderer. Indicator cones are angled outward and down to bring the pools closer to the bumpers. Side cones are shorter and dimmer. Reverse cones point down behind the car. Stock lamp appearance, pulse timing, and existing beam records are preserved.

## Runtime paths

The hooks and address checks live in `src/mod.cpp`. Addresses below are relative to the supported FH2 game executable.

| Address | Function | Responsibility |
| --- | --- | --- |
| `0x2A9431` | `observe_player` | Reads local Extra Options hazard, left and right request bytes from the car at `+0x51BB`. Tracks the driven car and cockpit camera for audio. |
| `0x13B6E73` | `observe_light` | Runs before the native transform setters on the lit branch. Reads each vehicle's presentation, asset, lamp and manager from `r14`, `rsi`, `rdi` and `r12`. Classifies lamps, reads the native intensity and allocates missing beams on demand. |
| `0x13B6F0A` | `update_projections` | Runs after both native lamp-update branches, including the branch that sets intensity to zero. Updates mod-owned projections using the native intensity and the interpolated pose. This common exit keeps supplemental side beams in sync through the off phase and cancellation. |
| `0x10E3680` | `destroy_light` | Releases supplemental beam records and private presets when the owning native light handle is destroyed. |

`signal_side` lists the supported native signal types. The dedicated right and left types are 20 and 21 and hazards use type 22. Sequential and shared housings have additional types. Shared housings use the presentation's dedicated indicator pulse at `+0x1B70 + type * 4`, choosing slot 20 or 21 for the corresponding side. Reverse uses type 1. Visuals use each vehicle's own presentation state. Local Extra Options requests still gate cockpit audio.

`add_beam` needs a valid native mapping and glow preset for the emitter's colour, plus a beam preset from the same vehicle for the projection template. It clones the template into a private preset. A beam already attached to the native handle takes precedence. The mod tracks ownership by light manager and native handle. The first-attachment log applies to any supported projection, including reverse. It cannot identify which vehicle or lamp succeeded.

Native side emitters use their own positions. For mesh-only fender and mirror markers, `src/repeater_locations.inc` stores 82 pairs of front indicator coordinates and marker centres, in integer millimetres in car space. The lookup is keyed by the exact quantized front-emitter coordinates and therefore requires a supported front emitter. The side projection follows that front emitter's pulse and interpolated transform. Stock mesh-only markers with no lookup match need verified geometry and a pulse source.

## Mesh-only compatibility cases

| Stock vehicle archive | Observed in 0.1.3 | Verified in the local stock `Lights.bin` |
| --- | --- | --- |
| `BMW_Z4_11.zip` | No indicator beams | Zero instances of the signal types recognized by `signal_side`. The current allocation path has no native indicator instance to attach to. |
| `TES_ModelS_14.zip` | No indicator beams | Zero recognized signal instances. The archive has a fender-side-marker mesh, but the current fallback requires a native front indicator anchor. The mesh name alone does not establish an active repeater. |
| `LAN_Delta_92.zip` | Rear beams work. Front and side beams are missing. | Exactly two recognized signal instances, types 20 and 21, both in the rear lamp assemblies at approximately `z = -1.745 m`. Front bumper and fender marker meshes are present. No recognized front emitter is available to drive the front or side lookup. |

### Delta mesh indicators in 0.1.4

The Delta's bumper and fender marker assets contain distinct left and right bulb meshes using `gls_lightBulb_L` and `gls_lightBulb_R`. These can flash on screen without an entry in `Lights.bin`. The user confirmed both front and side bulbs flash when the signal is activated. The bumper and fender positions come from the corresponding stock mesh bounds.

0.1.4 uses each Delta rear indicator as the parent for a front bumper beam and a shorter fender repeater beam on the same side. All three use that rear indicator's native pulse. The supplemental origins use the verified mesh coordinates, offset from the native rear locator and transformed with the current rendered pose. The two supplemental beams turn off on the native off path and are released with their parent handle. The material shader input itself has not been traced. Visual synchronization and alignment for 0.1.4 remain to be checked in game.

### Cars without native turn-signal emitters in 0.1.5

The shared mesh projection path reads the left and right indicator amounts directly from each rendered presentation, including on cars with no indicator instances. A reverse locator identifies the geometry record and ties the supplemental lights to a native lifetime. Its reverse-light intensity is independent of the indicator pulse. The mod creates its own front, side and rear projectors in the common light-update hook. The projectors use the current presentation rotation and translation, are dark when their side amount is zero, and are released with their anchor. Cockpit audio uses the same pulse for the local car.

`mesh_indicator_layouts` supplies measured layout positions for BMW Z4 and Tesla Model S. The side positions come from the marker meshes. Front and rear origins are estimates from the stock lamp assemblies, and mesh-only projections use an amber fallback because there is no native indicator glow preset to sample. Check colour, alignment and timing in game. Additional models with mesh-only signals can use the same path by supplying geometry records.

### Remaining investigation

The archive inspection explains the coverage gap in the current attachment path. The exact material or animation channel that makes each missing lamp flash in game still needs verification.

1. Reproduce each case with left, right and hazards at night. Identify the stock meshes that actually flash, their positions, and positive and zero phases in the live vehicle presentation. Use the Civic as a control.
2. Resolve a pulse per side from the vehicle presentation or the stock material animation. Check both AI and player-driven cars. The local Extra Options flags alone cannot drive traffic or remote vehicles.
3. For proven mesh-only indicators, supply model-space origins and use the owning vehicle's interpolated transform. Allow front and side beams to use the verified per-side pulse even when there is no native front handle. The Delta implementation uses the verified rear lamp as its pulse source. Compare it with the front and side flashes in game.
4. Tie supplemental records to a verified vehicle lifetime, including despawn and car changes. Check for duplicate native beams and confirm darkness on the off phase, cancellation and renderer culling. Keep any car-specific coordinates in data, with native locators taking precedence.

## Cockpit audio

The mod plays one recorded click per visible pulse edge in supported driver's cockpit cameras. Hazards produce one click per edge. Chase, bumper, replay and Photo Mode remain quiet. AUTO uses vehicle make and model year when the platform exposes car info. A forced profile applies to every car. The MODS menu persists the chosen profile and volume locally.

Six on/off pairs are embedded as mono 24 kHz, 16-bit PCM WAV resources. `assets/CREDITS.md` tracks their sources. Profile 1 is the recut Toyota relay, profile 4 is the Peugeot relay replacement, and both profile 6 Kia clips are peak-normalized to 19,000 on the signed PCM scale.

## Build and verification

- Target FH2 build 1.0.0.64 on Azimuth for Windows and FH2 Mod Platform 2.9.10 or later. Enable turn signals and hazards in Extra Options to drive the local car's indicators.
- Configure CMake 3.21 or later with an x64 Windows toolchain and set `FH2_PLATFORM_INCLUDE_DIR` to the directory containing the platform's `fh2mod.h`. Build the `FH2BetterBlinkers` target. CMake supplies the DLL version and `src/resources.rc.in` embeds the WAVs and the `suderek` author metadata.
- Put the DLL in the local Azimuth `fh2-mods` directory and look for the BetterBlinkers ready line in `platform.log`. Verify behaviour in game separately. GitHub release checking is provided through the platform.
- Retest the Civic and the three compatibility cases. Check reversing and cancellation, motion and car changes, a car without physical repeaters, and lit indicators on traffic, Drivatars and another player. Compare cockpit and chase audio and the Kia profile against the others.
- Keep machine paths, local skills, credentials, downloaded originals and test DLLs outside the repo. Development commits go to `initial-dev` without AI co-author trailers. Stock vehicle assets are inspected locally.
