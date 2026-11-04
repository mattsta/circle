# Phase Garden guide

This guide covers the standalone `phase-garden` firmware. For Phase Garden inside the
seven-app gallery, use the [gallery guide](gallery-guide.md). The `circle installation`
commands below target standalone firmware; gallery firmware uses `circle gallery` commands.

Each dial controls its own living world. The devices exchange rhythm, touch-focus and
interaction controls over their own radio network. They can respond to one another while
showing different scenes. A computer is only needed for deployment and operator commands.

## Start playing

1. Match the color of your large central number to the marker on the orbit. The large
   board is amber; the small board is cyan. That color stays yours when the artwork changes.
2. Turn clockwise to increase, counterclockwise to decrease. In the four phase scenes
   this changes your natural rhythm; in Gravity
   it changes your attractor's mass. Fast turns make larger, bounded changes.
3. Touch and drag. The touch angle moves the focus around the center; distance from the
   center changes spread. In the phase scenes, touching also creates a visible pulse.
   Touch pressure is not measured.
4. Click and release the dial to cycle **Race → Duet → Repel → Field → Gravity → Race**.
   This changes only the device you pressed.

The number in hertz is a rhythm setting, not the screen refresh rate. **0.700 Hz** means
0.7 turns per second, about 1.43 seconds per turn in Race once temporary momentum fades.
Attraction and repulsion can change the actual speed in the other scenes. Both screens
target about 25 frames per second independently of this setting.

## Choose a scene

| Scene       | What it does                                                                                                                                                | Try this                                                                                                                            |
| ----------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------- |
| **Race**    | Your rhythm runs freely. Peers remain visible but do not pull your phase. Faster markers overtake slower ones.                                              | Give one dial a higher frequency and watch it lap the other.                                                                        |
| **Duet**    | Your phase is pulled toward the fresh peers' phases. Close rhythms can settle into a shared rhythm when attraction is strong enough.                        | Set both near the same frequency, then hold and turn to increase pull.                                                              |
| **Repel**   | Your phase is pushed away from the peers' phases. With two similar rhythms, the markers tend toward opposite parts of the orbit.                            | Set both to Repel with similar frequencies. Adding nodes does not guarantee evenly spaced markers.                                  |
| **Field**   | Attraction and the filament shape respond to filtered radio strength. It reacts to relative signal changes and changes around the devices.                  | Move a hand near a board or change their orientation, then wait for the gentle response. It does not measure distance or direction. |
| **Gravity** | A local field of 64 particles moves around your attractor and fresh peers' attractors. Touch places your well, turning changes mass, and holding boosts it. | Drag your wells apart, then hold one dial to strengthen its pull.                                                                   |

Race, Duet, Repel and Field share the filament artwork; their difference is the rule that
changes rhythm and interaction. Gravity uses a separate particle simulation. Each screen
has its own particles, so the two screens need not show identical particle positions.

## Use the dial and touch controls

| Gesture                   | Phase scenes                                                              | Gravity                                                                 |
| ------------------------- | ------------------------------------------------------------------------- | ----------------------------------------------------------------------- |
| Turn                      | Change natural frequency, 0.05–4.00 Hz; quick turns add a temporary swirl | Change attractor mass                                                   |
| Hold and turn             | Adjust pull or repulsion strength; the value reads `PULL`                 | Adjust drag; the value reads `DRAG`. Higher drag settles motion faster. |
| Touch down                | Plant a focus and pulse                                                   | Place your attractor                                                    |
| Drag                      | Change focus angle and filament spread                                    | Move your attractor by touch angle and radius                           |
| Short press and release   | Next scene on this device                                                 | Next scene on this device                                               |
| Hold at least 1.1 seconds | Toggle this device between group participation and SOLO                   | Keep the temporary 3× mass boost; release returns to normal mass        |

A hold-and-turn gesture suppresses the scene change on release. In Gravity, holding also
boosts mass while adjusting drag. A brief press released before 1.1 seconds still counts
as a scene change; hold past that threshold for a boost without changing scene on release.
Gravity touch positions are constrained to the inner arena to keep the simulation bounded.

Changing modes does not reset the rhythm. The filament rotation continues across turns
and through phase-scene changes; touching smoothly reshapes it. Returning to Gravity
resumes its existing particles. An explicit operator preset deliberately resets particles.

## Understand what is shared

**A mode is a local response rule, not a group-wide selection.** Pressing one dial leaves
the other dial's mode alone. Every participating board broadcasts its current state,
including mode, phase, frequency, focus, spread, interaction strength and button state.
Receivers use those values according to their own selected scene.

For example, put amber in Race and cyan in Duet. Amber keeps its own rhythm; cyan tries
to follow amber. Put amber in Repel and cyan in Duet and they apply opposing response
rules. Mixed scenes are allowed: a Gravity screen interprets a peer's shared focus and
interaction strength as an attractor even when that peer displays a phase scene.
That peer's held button also boosts its well in the Gravity view. The same interaction
strength control becomes mass in Gravity and pull or repulsion in the phase scenes;
switching modes keeps its current value. Frequency similarly becomes the drag control
in Gravity, then the rhythm setting again when you return to a phase scene.

The shared state does not remotely turn your dial or replace your mode, frequency,
brightness or settings. There is no permanent leader or scene-lock feature. An operator
can set all connected boards to the same mode once:

```sh
uv run circle installation mode gravity --board all
```

Subsequent physical clicks remain local. To set different scenes explicitly:

```sh
uv run circle installation mode race --board large
uv run circle installation mode duet --board small
```

The group supports up to 16 logical devices, with unique IDs and stable identity colors.
Use the host group simulator to exercise larger groups before adding physical boards.

## Read the status

| Display          | Meaning                                                                                        |
| ---------------- | ---------------------------------------------------------------------------------------------- |
| **LINK 1**       | One other device has fresh state. The number excludes you.                                     |
| **SEEK**         | You are participating but have no fresh peers yet. Local animation continues.                  |
| **SOLO**         | Group participation is disabled on this device. Long hold in a phase scene to rejoin.          |
| **dBm** in Field | Filtered received signal strength; a less negative number is stronger reception.               |
| **CALIBRATING**  | A ten-second radio-range collection is in progress.                                            |
| **ID COLLISION** | Two active devices claim an identity that must be unique. Recommission the conflicting device. |

After half a second without fresh state, a peer stops influencing the world. Local motion
continues during an outage. Stale radio measurements ease toward a neutral artistic value.
The devices need power, but no Wi-Fi access point or running host application.

## Save and operate an installation

Physical play changes the current session. Use an explicit save to retain the current
mode, frequency, interaction strength, focus, hue, brightness and participation setting
across restart. Phase, pulse, button state and temporary momentum are not saved.
The brightness setting controls ambient lights; it does not adjust the LCD backlight.

```sh
# Save the current settings on all connected registered devices.
uv run circle installation configure --board all --save

# Apply and save a quieter Duet preset.
uv run circle installation preset quiet --board all --save

# Inspect state or collect a recording for offline analysis.
uv run circle installation inspect
uv run circle installation record --seconds 60 --rate 20
uv run circle installation replay .circle/runs/RECORDING_DIRECTORY
```

Field uses changes around a slow signal baseline by default. To use a measured range,
run `uv run circle installation calibrate --seconds 12` while varying the boards' position
or shielding. Calibration needs at least 20 samples and 6 dB of variation in ten seconds;
an insufficient collection keeps the previous mode and limits. Save afterward to retain
an accepted calibration. CSI is a separate experiment and is not a gesture control.

See [architecture](architecture.md) for the runtime and radio behavior, and
[animation design](animation-design.md) for continuous motion and shape geometry.
