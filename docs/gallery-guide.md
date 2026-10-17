# Circle gallery guide

The gallery contains seven independent instruments on each dial: Phase Garden, Polyrhythm,
Radio Weave, Time Microscope, Field Loom, Sensor Observatory and Metrics Lens. You can switch between them without a firmware upload. Each board chooses
its own app; both can play the same instrument or show different pieces.

## Open the gallery and help

**Double click the dial** to open the gallery. Turn to choose a card and click to open it.
Double click again to close it. The cards are Phase Garden, Polyrhythm, Radio Weave,
Time Microscope, Field Loom, Observatory, Metrics Lens, Help,
Sensors, Save Settings and Back. Help shows the active app's controls; turn through its
pages and click to return. The startup screen briefly reminds you of the double click.

Single clicks wait briefly so they can be distinguished from a double click. A hold means
about 1.1 seconds. Holding and turning suppresses a click on release. Clockwise increases
the selected value on both models. The large board's identity color is amber; the small
board's is cyan. The central value or local marker uses that stable identity color.

Opening a menu or help does not stop the clock or radio. Menu gestures do not change the
obscured app's controls. Switching apps retains their in-memory models; choosing an app
also saves that selection for the next startup. Save Settings explicitly retains the
current app's parameters and the shell's brightness, participation and tempo. Each app
has its own settings; original standalone Phase Garden presets remain separate.

## Phase Garden

Turn to change rhythm, touch and drag to shape the focus, and click to cycle Race, Duet,
Repel, Field and Gravity. Hold and turn adjusts interaction strength. Gravity maps those
same controls to mass and drag; holding temporarily boosts mass. A long hold in the phase
scenes toggles group participation; in Gravity it remains a boost.

Phase Garden interacts with fresh Phase Garden peers. Different Garden modes still work
together, as described in the [Phase Garden guide](phase-garden-guide.md). A board running
a different gallery application remains visible in the gallery membership but does not
silently become a phase peer. Continuous filament rotation and eased shape changes remain
part of this adapter.

## Polyrhythm

The outer ring is your track. Filled cells are beats; the moving ring marks the current
step. Inner colored markers show other Polyrhythm tracks. Each track can have a different
length and rotation while following the shared tempo.

| Control           | Action                                                                                                                          |
| ----------------- | ------------------------------------------------------------------------------------------------------------------------------- |
| Touch a ring cell | Turn that beat on or off                                                                                                        |
| Drag over cells   | Paint beats on or erase them, according to the first cell touched; crossing a cell twice in one stroke does not toggle it twice |
| Turn              | Rotate your pattern around the ring                                                                                             |
| Click             | Mute or unmute your track                                                                                                       |
| Hold              | Increase track length by four, up to 32, then return to 8                                                                       |
| Hold and turn     | Change **group tempo**, 40–240 BPM; this affects all gallery clocks                                                             |

Each step is a sixteenth note: four steps per quarter-note beat. A 16-step track therefore
lasts four beats; a 12-step track repeats every three beats. Combine different lengths for
evolving relationships. Tempo requests from either device go to the current clock leader
and receive acknowledgements. The lowest present node ID leads, regardless of which app
it displays. The clock continues locally during disconnection and corrects gradually after
acquisition. Initial synchronization may align the clock once; later correction does not
rewind it. Timing telemetry is arrival-based and does not certify musical/audio precision.

This is a **visual instrument**. Audio is deferred; neither board has an identified onboard
speaker, buzzer, audio amplifier or codec in its pinned schematic/factory examples.

## Radio Weave

Radio Weave is a separate flowing artwork driven by a selected real measurement. Turn to
change motion energy. Click to cycle **RADIO → TOUCH → MOTION**. Hold to pause/resume its
motion; hold and turn changes its palette. Touch also supplies the contact/radius input
when TOUCH is selected. The colored central number is the energy setting; while held it
shows the palette hue. The second line names the source and its eased modulation percentage.

RADIO uses filtered signal changes relative to a slow baseline. Move a hand near a board
or vary its orientation and observe the response. `RADIO WAIT` means there is no fresh
measurement; the value eases toward neutral. TOUCH combines contact with distance from
the center. MOTION follows recent encoder activity and decays when turning stops.

RSSI does not give distance or direction. Touch pressure, IMU, ranging and microphone
readings are not invented. The Sensors card shows actual RSSI availability, membership
and clock leader. Different apps can still supply radio packets for this shared signal
measurement without sharing application state.

## Time Microscope

Explore the last approximately 60 seconds of **this device's measurements**, acquired at
10 Hz while any app runs. Turn clockwise to move further into the past; turn back to approach
the present. Click toggles LIVE/HOLD. Hold and turn selects a 2, 4, 8, 16, 32 or 60-second
window. Tap the top of the screen to cycle measurement; drag across the plot below it to seek
within the displayed window (older on the left). A long hold bookmarks the selected sample;
a white vertical line shows that bookmark when it is in view.

The large colored number is the selected sample; the graph ends at that sample on the
right and shows earlier samples to its left. The lower line gives age and window length.
Holding a view keeps its time anchored while acquisition continues. When that sample is
overwritten, HISTORY EXPIRED appears and the view clamps to the oldest available sample;
click for live or scrub to choose another time. Bookmarks expire with their samples.

History and bookmarks are bounded, volatile RAM: switching apps retains them, rebooting
clears them. Save Settings retains channel/window, and starts live on reboot. This release
does not import host recordings or remotely scrub another dial. The serial recording/replay
commands remain available independently.

## Field Loom

Forty-eight particles draw short colored trails through a continuous flow field. Turn to
increase flow energy; hold and turn changes palette. Touch and drag to place an attractor.
Click reverses circulation; long hold pauses/resumes the particles. Your attractor marker
uses your identity color. Another device running Field Loom contributes its touch attractor
in its own identity color while its state is fresh. Attraction ends when contact ends or
the peer state ages beyond 500 ms. The particles belong to each screen; this is a shared
field interaction, not particle ownership transfer or synchronized particle positions.

All particles and trails have fixed limits; integration and speed are bounded. With no
peers it remains a complete local artwork. Save Settings retains energy, palette, direction
and pause state; it never restores a held touch. Particle positions restart on reboot.

## Sensor Observatory

Turn to select RADIO dBm, DIAL ENERGY %, TOUCH RADIUS %, PEER COUNT or CLOCK ERROR ms.
Hold and turn changes the same history window as Microscope. Click holds/releases the view;
long hold returns live. History continues while held. The colored number is the selected
measurement, and gaps or WAITING mean that measurement was unavailable.

RSSI is filtered received strength, never distance or bearing. Dial energy is a normalized,
decaying activity measure, not RPM. Touch radius is normalized distance from the center,
zero without contact, not pressure. Peer count is gallery membership (five-second expiry).
Clock error is the follower's arrival-based estimate; it is unavailable on the clock leader,
when disconnected, or after a second without a valid clock update. The clock plot clamps
at ±75 ms for display; the numeric value retains the measured magnitude within its encoded
range. Other plots use fixed ranges so zooming time does not exaggerate amplitude.

## Operator commands

Metrics Lens is the host-backed live dashboard: turn selects a page, click switches
gauge/trend, hold freezes presentation and hold-turn/touch changes time window. Source
freshness continues aging while held. See the [metrics guide](metrics-guide.md) for real
localhost metrics, push ingestion, exact P&L values, separate board layouts and API examples.
The system feed groups CPU/memory/disk on SYSTEM and receive/transmit throughput plus
host Wi-Fi RSSI on NETWORK. Both boards can show either page; units sit beside values.
CPU BUSY, MEM USED and DISK USED identify what each percentage means.
The original six instruments still work without a host; Metrics Lens labels absent data
instead of supplying invented values.

```sh
uv run circle gallery list
uv run circle gallery inspect
uv run circle gallery select polyrhythm --board all
uv run circle gallery configure --board small --steps 12 --save
uv run circle gallery configure --board large --tempo 120
uv run circle gallery select radio-weave --board small
uv run circle gallery configure --board small --source motion --intensity 0.7 --save
uv run circle gallery select time-microscope --board small
uv run circle gallery configure --board small --trace-channel 1 --trace-scale 3
uv run circle gallery configure --board small --scrub 20
uv run circle gallery bookmark --board small
uv run circle gallery configure --board small --live on
uv run circle gallery select field-loom --board all
uv run circle gallery configure --board all --flow 0.7 --freeze off --save
uv run circle gallery select sensor-observatory --board large
uv run circle gallery menu --board all
uv run circle gallery help --board large
uv run circle gallery save
uv run circle gallery record --seconds 60
uv run circle gallery replay .circle/runs/RECORDING_DIRECTORY
uv run circle gallery radio-probe
uv run circle gallery radio 1-lr --board all
uv run circle gallery configure --board all --tx-power 8
uv run circle gallery qualify --seconds 45
```

Configure parameters for the selected app; incompatible parameters are rejected. Device
selection accepts inventory names, aliases, comma-separated selections or connected
registered devices with `--board all`. A group tempo command waits for observed convergence;
other commands receive correlated replies. Recordings and qualification results live under
`.circle/runs`. Qualification temporarily changes applications/settings and restores their
initial values; leave the controls untouched during it.
Trace channel indexes are radio=0, dial=1, touch=2, peers=3, clock=4; scale indexes 0–5
select 2–60 seconds. Scrub age uses nominal 100-ms samples. New-app view snapshots advertise
channel/window/live state but do not change another device's local view.

Radio probing compares channels 1, 6 and 11 with standard and long-range PHYs, at configured
maximum transmit-power caps of 19.5 and 8 dBm. It measures valid application snapshots in
both directions and retains a candidate with sufficient delivery, or restores the initial
configuration if none qualifies. These are configured power caps, not measured radiated
power. Keep the boards still during comparison. Profiles and power caps are retained in
their own namespace. Repeat the comparison when the placement or installation changes;
the selected profile still needs the full application/recovery qualification.

The devices need power, but no router or host to play. Gallery discovery requires gallery
firmware on participating boards. Switching back to standalone firmware uses the existing
content-addressed release deployment workflow, with a full recovery backup before flashing.
Applications in this release are compiled into the gallery host. Selecting them is instant;
installing new application code still requires rebuilding and deploying the host firmware.
The [persistent project plan](gallery-plan.md) defines later applications and acceptance
criteria; [progress](../projects/gallery-progress.json) distinguishes built features from
queued work and human checks.
