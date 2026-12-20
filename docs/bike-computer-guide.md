# Exercise bike computer

Bike Computer is standalone firmware for the 240 × 240 CrowPanel `small` display. It
expects one normally open reed-switch closure for each complete pedal revolution.

## Install and try it

Complete [device registration](../README.md#register-your-device) for the small
display. Substitute your registered name for `my-dial`.

```sh
uv run circle project build bike-computer --board my-dial
uv run circle release create --board my-dial --build BUILD_DIRECTORY
uv run circle release plan --board my-dial --release RELEASE_DIRECTORY
```

Use the path printed by the build for `BUILD_DIRECTORY`, then use the path printed by
release creation for `RELEASE_DIRECTORY`. Review the plan before deploying. Deploy
backs up the board's flash before replacing its firmware.

```sh
uv run circle release deploy --board my-dial --release RELEASE_DIRECTORY
```

To try the interface before wiring the bike, hold the dial to open **Setup**, turn
to **Try Demo**, and click.
Click again to start. Demo cycles through three cadences and a rest period. To
leave, hold the dial until **Exit Demo** appears, then click to return to your
previous input. The demo uses a separate ride, and reboot returns to the saved
input.

Turn the dial to browse five pages. Click to start, pause, or resume. Hold to
open Setup, which pauses a running ride. In Setup, turn to browse, click a field
to edit it, turn to change its value, and click again to save. Hold to cancel an
edit or leave Setup. Open **Reset Ride** to clear the ride before changing the
input, distance scale, rider mass, or calorie model. Settings survive a reboot. Ride
totals and sparklines are kept in RAM.

| Page     | What it shows                                                                                                                                                                                      |
| -------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Time     | Elapsed time while the ride is running, excluding manual pauses. A time goal adds a countdown.                                                                                                     |
| Speed    | Virtual km/h using **Meters / Turn**, with cadence below it. RPM becomes the main reading when the scale is off.                                                                                   |
| Cadence  | Current pedal RPM in large type, with a cadence chart and pace feedback. **Target Cadence** and **Band Half Width** set the pace band. A target of 80 and half width of 10 gives a 70–90 RPM band. |
| Distance | Pedal turns or virtual kilometers after calibration. A distance goal adds remaining kilometers.                                                                                                    |
| Calories | Estimated kilocalories from the selected **Calorie Model**. A calorie goal adds a remaining estimate.                                                                                              |

The Speed, Cadence, Distance, and Calories charts cover roughly the last two
minutes of a ride when those metrics are available. Distance and calorie charts
show cumulative totals. A goal adds a progress
ring and keeps counting after you reach it. Set any goal to zero to turn it off.

## Standby and wake

After a minute without pedal turns or dial activity, the display and base lights
go dark. The sensor and any active Bluetooth connection keep running. A pedal
turn, dial turn, or dial press brings the display back. A press used to wake the
screen leaves the current ride controls alone. Demo keeps the screen on.

In **Wired**, after five minutes of inactivity, the ESP32 enters light sleep
when no Bluetooth collector is connected. A pedal movement or dial press
wakes it. If the bike stopped with the switch closed, the release wakes the
display and the next closure counts as a turn. Light sleep retains totals and
excludes the sleeping time from the ride timer. A paused ride stays paused.
Bluetooth advertising resumes on wake if it was enabled. Move the pedals or
press the dial before looking for a sleeping Circle from a phone or watch.

**Remote** and **Send** keep ESP-NOW awake with the screen off. When **Wired**
enters light sleep, it shuts down ESP-NOW if you were previously using it.
Use a USB power source that keeps its output on at low current for pedal wake.
An always-on port or a wall USB adapter works around a battery pack that
switches its output off during standby.

For an overnight wake or current check, let the display go dark, wait until
light sleep, then move the pedals or press the dial. The USB console reports
`power`, completed `light_sleeps`, and the last `sleep_result`.
Measure at the 5 V input to include the display and board electronics.

## Read the base lights

The small CrowPanel has five individually addressable RGB LEDs on GPIO48 and a
separate power indicator on GPIO40. One base light is reserved for Bluetooth
except during a goal signal. If the base is too bright, hold the dial and turn
off **Ride Lights**. While the **Ride Lights** setup card is selected and the
setting is on, the ring holds red, green, and blue for one second each, then
moves one white light around the base. Watch the edge of the base to check
all five positions. The pattern uses Elecrow's test brightness.
[Elecrow board guide](https://www.elecrow.com/wiki/CrowPanel_1.28inch-HMI_ESP32_Rotary_Display_Arduino_lesson1.html)

| Pattern                                | Meaning                                                                       |
| -------------------------------------- | ----------------------------------------------------------------------------- |
| One blue light                         | Dim while Bluetooth is discoverable, brighter while a collector is connected. |
| One amber light                        | Cadence below your target band.                                               |
| Four green lights                      | Cadence in range.                                                             |
| Two red lights                         | Cadence above your target band.                                               |
| Two amber lights                       | Waiting for a remote sensor or its link has dropped.                          |
| One teal light or two dim white lights | Ride running without a pace reading, or ride paused, respectively.            |
| All five lights briefly green          | You reached a time, distance, or calorie goal during the ride.                |

Choose **Try Demo** to see the same preview, then click to start
the simulated ride. Demo uses your configured cadence band or a temporary
70–90 RPM band when your target is off. With that temporary band, the demo
cycles below, inside, and above the band before resting.

If the preview stays dark, connect the small Circle by USB and run
`uv run circle monitor --board small --seconds 5`. In the serial capture,
`base_led_tx` reports the transmission result, `base_led_gpio48` reports
whether the latest frame's color data and pulse widths were read back at the
ESP32 pin, and `base_led_pixels` counts the pixels commanded to light in the
last successful transmission. A passing pin check confirms the signal at the
ESP32. Visual confirmation is needed for the LEDs themselves.

## Connect the reed switch

Disconnect the reed switch from the original bike console. Use a continuity meter
to confirm the two wires are an isolated, normally open contact that closes once
per full pedal turn. With the CrowPanel powered off, connect those two wires to
**RX** and **GND** on the external UART connector. RX is GPIO44 on the MCU side
of the level shifter. On the Elecrow V1.0 schematic, this is connector `J34`,
pin 1 for RX and pin 4 for ground. Leave **TX** and **5V** open. Verify the
connector orientation against your board revision before connecting it. The
[Elecrow board documentation](https://elecrow.com/wiki/CrowPanel_1.28inch-HMI_ESP32_Rotary_Display.html)
links to the schematic. Use the native USB port for the Circle console and updates.

- **Wired** reads the switch on the display at the handlebars.
- **Send** reads the same switch wiring on a second small CrowPanel and publishes
  the turn counts on ESP-NOW channel 6. Set the handlebar display to **Remote**.
- A [screenless ESP32 sender](#use-a-screenless-sender) can also supply
  **Remote** mode. Run one sender nearby when starting Remote. The display
  follows the first sender it hears until you re-enter Remote mode or reboot it.

In Remote mode, missing reports show **Sensor Lost**. If the sender stays powered
and the ride keeps running, later reports recover cumulative turns after a gap.
After a sender restart, the display shows **Sensor Reset** and uses the first
new report as the baseline. For the most repeatable totals, start or resume a
remote ride before pedaling so the first report establishes the baseline.

To compare the detected count with the bike, turn the pedals 20 times and check
the change in `source_turns` using the USB console. At a steady one turn per second,
the Speed page should read around 60 RPM after two turns.

```sh
uv run circle monitor --board my-dial --seconds 30
```

## Use a screenless sender

Use `esp32-c3-supermini` for an **ESP32-C3 Super Mini** with 4 MB flash and
native USB-C. With the sender powered off, connect an isolated, normally open
reed contact between **GPIO4** (marked **4**) and **GND**. The firmware
supplies the pull-up. The common board has a blue LED on GPIO8 and a BOOT
button on GPIO9. Both pins are reserved for board functions. The same sketch
also builds as `esp32-s3-n8` for an 8 MB ESP32-S3 with native USB.
[Super Mini pinout and schematic](https://dl.artronshop.co.th/ESP32-C3%20SuperMini%20datasheet.pdf#page=2)

```sh
uv run circle project build bike-computer --board esp32-c3-supermini
uv run circle release create --board esp32-c3-supermini --build BUILD_DIRECTORY
```

Connect through native USB, find the sender's serial with `uv run circle devices`,
and register it as a separate device. If the Super Mini does not enumerate,
hold **BOOT**, tap **RESET**, then release **BOOT** to enter the ROM loader.
Use the registered name in the release plan, deployment, and monitor commands.
[Espressif USB flashing guide](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/get-started/establish-serial-connection.html)

```sh
uv run circle inventory add --name bike-sensor --serial USB_SERIAL --model esp32-c3-supermini
uv run circle release plan --board bike-sensor --release RELEASE_DIRECTORY
uv run circle release deploy --board bike-sensor --release RELEASE_DIRECTORY
```

Power the sender, select **Remote** on the display, wait for the sensor to
connect, then start the ride. If the sender has already gone to sleep, move
a pedal to wake it before starting the ride. The sender broadcasts four
cumulative snapshots per second on channel 6 while awake. After 30 seconds
without a turn it shuts down the radio and enters light sleep. **Sensor Lost**
is expected during that pause.
Pedaling wakes the same session, including the first closure. If the bike
stopped with the contact closed, opening it wakes the sender and the next
closure counts as a turn. Keep the receiver on to recover cumulative counts
across the pause. The sender's USB log reports `source_turns`, `radio_ready`,
and completed `light_sleeps`.

### Power a screenless sender

Bench-test the Super Mini from **5 V over USB-C**. For a battery connection
on the **3V3** pin, use a regulated 3.3 V supply rated for **at least 500 mA**
at the battery's low-voltage end, with USB unplugged. Wi-Fi transmit bursts
can reach several hundred milliamps. A full LiPo reaches 4.2 V, so use a
protected cell with a suitable charger and 3.3 V regulator. Two NiMH cells
need a boost regulator. Two primary lithium cells need a buck-boost regulator
to cover their voltage range. Keep a CR2032 for a lower-current design.
[ESP32-C3 hardware design guidelines](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32c3/schematic-checklist.html#power-supply)
· [LiPo cell specifications](https://www.adafruit.com/product/1578)
· [CR2032 discharge data](https://energizer.com/wp-content/uploads/2025/01/cr2032.pdf)

For one hour of pedaling per day, budget **70–110 mA awake** and **0.5–2 mA
asleep** at the 3.3 V rail as starting assumptions for a low-overhead module
carrier. That is about **0.27–0.52 Wh/day**. The table uses 80% of nominal
battery energy to allow for conversion losses and cutoff. These are estimates
for the sender alone. The C3's typical 130 µA light-sleep figure is for the
chip. The Super Mini's regulator, power LED, and reed pull-up add to the
current measured at the board.
[ESP32-C3 chip current figures](https://documentation.espressif.com/esp32-c3_datasheet_en.pdf#page=57)

| Battery                                                                    | Nominal energy | Estimated days at one hour of riding per day |
| -------------------------------------------------------------------------- | -------------: | -------------------------------------------: |
| Protected 500 mAh LiPo, 3.7 V                                              |        1.85 Wh |                                          3–6 |
| Two 800 mAh NiMH AAA in series                                             |        1.92 Wh |                                          3–6 |
| Two primary lithium AAA in series, assuming 1,100 mAh at the intended load |        3.30 Wh |                                         5–10 |
| Two 2,000 mAh NiMH AA in series                                            |        4.80 Wh |                                         7–14 |

A USB pack is convenient for bench testing. Use a port that keeps delivering
power when the sender sleeps. To estimate lifetime for the installed board,
measure average draw during a ride, then again after 30 seconds parked. Repeat
standby with the reed open and held closed, and verify that the pack still
powers the first turn after a long pause.

## Pair a Bluetooth fitness collector

In **Wired** or **Remote** mode, hold the dial, turn to **Bluetooth**, and click
to enable it. Bluetooth starts off on a fresh install. The display advertises
as **Circle Bike** and accepts one Bluetooth collector at a time. On Apple Watch,
open **Settings → Bluetooth → Health Devices**, select **Circle Bike**, then start
an **Indoor Cycle** workout. The collector gets crank timing as you pedal, even
when Circle's local ride timer is paused. [Apple Watch cycling guide](https://support.apple.com/guide/watch/go-cycling-apd4cbc876c7/watchos)

For an app that accepts read-only Bluetooth Fitness Machine Service (FTMS) data,
pair **Circle Bike** as an indoor bike and click Circle's dial to start the local
ride. FTMS reports cadence, virtual speed, distance and elapsed time using
Circle's **Meters / Turn** setting. Pausing on Circle holds time and distance
and reports zero speed and cadence through FTMS. With the distance scale off,
only the cadence service sends data. Apps that require power or trainer controls
may skip the bike. [Bluetooth FTMS specification](https://www.bluetooth.com/specifications/specs/fitness-machine-service-1-0-1/)

Bluetooth suspends readings during Demo and while a remote sensor is missing.
Select **Bluetooth** again to turn it off and disconnect the collector. If a
second app cannot discover the bike, disconnect the first collector and retry.

On a Mac with Swift Command Line Tools, `uv run circle bike bluetooth-check`
discovers both profiles, reads their features, and records two notifications
from each. Enable Bluetooth on Circle with calibration set, then run the check
before pairing a Watch or phone. It can verify an idle bike. macOS may ask for
Bluetooth permission when the check starts.

## Set distance and calorie estimates

The reed switch supplies pedal turns and their timing. Bounce is filtered by
accepting at most one closure per 200 ms. The Speed page smooths the time between
valid turns so the reading moves gradually as you pedal faster or slower. When a
turn is overdue, the reading falls toward zero and reaches zero after four seconds
without a closure. Distance and the Console calorie model use the counted turns.

**Meters / Turn** sets the virtual distance scale in 0.1 m steps. Set it in
**Setup** before starting a ride. Without a scale the display uses RPM and pedal
turns. There are two ways to choose a scale:

- **Match the original console.** Record the change in its trip distance and
  count full pedal turns over the same interval. Cover enough turns for the
  distance display to advance by several increments, since its rounding can
  dominate a short test. Divide the distance change in meters by the number of
  turns. For example, 2.50 km over 500 turns gives 5.0 m per turn. Repeat at a
  different steady cadence if you want to check whether one scale fits both runs.
- **Choose a virtual wheel and gear.** Multiply the chosen wheel circumference
  by the number of virtual wheel revolutions per pedal revolution. A flywheel
  diameter and its drive ratio give the distance traveled by a point on its
  rim per pedal turn. Use that distance if you want the display to represent
  the flywheel. The pedal's orbit diameter gives the pedal's own path length.

The default scale is 4.5 m per turn, so 60 RPM shows 16.2 km/h and 1,000
turns show 4.5 km. This uses the desk bike trial readings as kilometers. If
your console uses miles for those readings, set **Meters / Turn** to 7.2.

The default **Console** calorie model uses 0.067 estimated kcal per pedal turn,
which gives 6.7 at 100 turns and 13.4 at 200 turns. To use an active-calorie
estimate based on rider mass and exertion, set **Rider Mass** and select
**Light**, **Moderate**, or **Hard**. Those settings use
`(MET − 1) × 0.0175 × rider kg × pedaling minutes` with 4.0, 6.8, or 8.0 MET respectively,
based on reference entries in the [2024 Compendium’s stationary bicycling table](https://pacompendium.com/bicycling/).
Only consecutive turns up to four seconds apart contribute pedaling time. Choose
effort based on the ride's resistance and exertion. A cadence-only sensor cannot
measure the force on the pedals, so two rides at the same cadence and selected
effort give the same estimate regardless of the bike's resistance setting.
