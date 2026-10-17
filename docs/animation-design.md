# Phase Garden animation design

The artwork should keep moving through oscillator wraps, parameter changes and temporary
radio loss. The rhythm model, local presentation and particle simulation have separate
state so a network snapshot or a saved preset cannot periodically restart the artwork.

## Keep angles continuous

The rhythm phase is normalized to one turn for compact radio snapshots. It is safe to
use that wrapped value in an integer-period sine or cosine. Multiplying it by a fraction
before rotation creates a discontinuity: `0.18 × phase` jumps backward each time phase
wraps from one to zero. The earlier renderer did this.

`State::stepInfluence` now returns the actual signed turn advance used by the oscillator.
`SceneMotion` integrates 0.18 of that travel into its own rotation. It wraps only complete
turns, whose sine and cosine endpoints coincide. This also handles reverse travel without
guessing direction from wrapped samples. Bounded rotation avoids losing float precision
over a long installation. Neither rotation nor eased visual parameters enter wire state
or persistent settings.

## Morph closed contours

Changing an integer lobe count with `floor` instantly replaces one shape with another.
Using a fractional count directly inside `sin(lobes × angle)` instead would leave the
contour open where angle reaches a full turn.

`filamentPoint` blends adjacent integer harmonics instead. Each contour stays closed,
and the blend matches on both sides of every lobe-count boundary. The renderer and native
regression checks use this same geometry function.

Touch focus, spread, palette, field strength and temporary swirl use an exponential
90 ms presentation time constant. Angular controls follow the shortest circular path.
Rhythm and simulation continue in elapsed time; numeric readouts and press feedback
remain immediate. Gravity uses its actual particle and attractor positions directly.

## Preserve responsiveness

Animation advances in the runtime tick, independently of drawing and serial reporting.
Elapsed time is clamped after a long stall, and gravity retains bounded substeps and
forces. Offscreen drawing presents complete frames. Steady operation targets 25 fps;
telemetry records render duration and input service gaps separately.

Changing scenes preserves oscillator phase and presentation rotation. Ordinary scene
changes retain Gravity particles; applying an explicit preset resets them deliberately.
The current design switches between filament and particle scenes directly rather than
crossfading them. Radio snapshots remain replaceable state; stale peers stop influencing
the simulation instead of replaying a queue of old movements.

## Verify the motion

`uv run circle protocol check` compiles and executes native C++ checks alongside the wire
conformance checks. They cover actual contour vertices around forward and reverse phase
wraps, rotation wraps, contour closure, all internal lobe-count boundaries, shortest-path
angle easing, equivalent elapsed time at 30 and 60 Hz, and bounded rotation after 200000
updates. The wrap regression requires less than half a logical pixel of travel for its
small time step; it would catch the old rotation jump.

Build both board adapters, then use `uv run circle installation qualify --seconds 60`
for rendering, input, persistence and outage checks on the attached devices. Leave the
controls untouched during the steady soak. Physical viewing remains necessary to assess
motion quality, brightness and readability; telemetry cannot see a powered-off panel or
judge perceived smoothness.
