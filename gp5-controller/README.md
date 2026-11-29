# GP5 Link for nRF52840

Control a Valeton GP-5's presets from your guitar, without reaching for the
pedal. GP5 Link runs on a Super52840 / nRF52840 board installed in the guitar.
It connects to the GP-5 over Bluetooth Low Energy (BLE), turns two pushable
guitar controls into preset switches, and provides a PWA (Progressive Web App)
for managing presets.

## The guitar and controller

<table>
  <tr>
    <td><img src="img/guitar-front-annotated.jpg" alt="Guitar front with the volume and tone controls labeled" width="600"><br><b>Guitar front:</b> the volume and tone controls are also momentary switches.</td>
    <td><img src="img/guitar-back-annotated.jpg" alt="Guitar back with the power switch and USB-C charging port labeled" width="600"><br><b>Guitar back:</b> the on/off switch and USB-C charging port.</td>
  </tr>
  <tr>
    <td><img src="img/board-front-annotated.jpg" alt="Super52840 front with volume, tone, and switch ground pins labeled" width="600"><br><b>Super52840 board, front:</b> switch connections.</td>
    <td><img src="img/board-back-annotated.jpg" alt="Super52840 back with B-minus and B-plus battery pads labeled" width="600"><br><b>Super52840 board, back:</b> battery pads.</td>
  </tr>
</table>

The stock guitar potentiometers were replaced with push-push potentiometers.
Their lock pins were removed so that pressing a knob works like a momentary
push button rather than a latching switch. The controls are called **volume**
and **tone** below.

The firmware expects normally open switch contacts between volume and D0
(P0.02), and between tone and D1 (P0.03), with the other contact of each
switch connected to GND. The inputs have internal pull-ups. Verify the actual
board pinout and wiring before connecting anything.

The photographed guitar has an on/off switch and a USB-C charging port on the
back. Before connecting a battery or charger, verify the board's battery
polarity, charging circuit, charge current, protection, and voltage range.
Never connect a non-rechargeable cell to a LiPo charging input.
This project uses a 3.7 V LiPo battery.

## Playing

1. Power on the GP-5 and the guitar controller with its rear switch. The
   firmware looks for the connectable BLE MIDI device named
   `GP-5 BLE Kalin`; a differently named pedal requires a source change.
2. The controller applies its current selection when the GP-5 MIDI connection
   is ready. Press and release the guitar controls to navigate:

| Gesture | Action |
| --- | --- |
| Press and release **volume** | Advance to the next slot in the current group. |
| Press and release **tone** | Move to the first slot of the next normal group. |
| Hold **tone** for more than 1.3 seconds | Select extended group 1. |
| Hold **volume** for more than 1.3 seconds | Select extended group 2. |
| Hold **tone**, then press and release **volume** while tone is still held | Select extended group 3. |
| Hold **volume**, then press and release **tone** while volume is still held | Select extended group 4. |

For the two-button gestures, complete the second press before the first
control reaches the hold threshold; otherwise its own extended-group action
may fire too. Release the remaining control afterward. The app describes holds
as two seconds, which is a convenient duration above the firmware threshold.

### Preset groups

The controller stores a map of **12 normal groups** and **4 extended groups**,
each with up to eight slots. A slot can select one of the GP-5's 100 presets
(numbered 0-99 in the app) or navigate to a particular group and slot. The
volume control advances through the slots; a navigation slot can redirect
playback, for example to loop a shorter group. Its destination must resolve
directly to a preset, not another navigation slot.

Tone advances through normal groups 1-12, then wraps to group 1; from an
extended group it returns to normal group 1. Each extended-group gesture
starts at that group's first slot, after which volume advances through it.
The map is configurable in the PWA, so the presets and navigation are not
fixed to a particular set list. Saving a map resets the controller selection
to normal group 1, slot 1.

After 15 minutes without a processed button action, the firmware saves the
selection and enters System OFF. Either button wakes it and also performs its
action. BLE traffic does not reset this timer. An unexpected power loss can
restore an older saved selection.

## Preset manager PWA

The [GP5 Link preset manager](docs/index.html) connects to **GP5 Proxy**, not
directly to the pedal: the controller
maintains the pedal link and exposes BLE MIDI and configuration services to
the browser. The app reads the controller's map and requests preset names from
the GP-5 through the proxy. If names cannot be retrieved, preset indexes
remain available.

1. Open the app from an **HTTPS** site or localhost in Chrome or Edge with
   Web Bluetooth support, on a supported desktop or Android device. Safari and
   Firefox are not supported. Opening the HTML file directly from GitHub does
   not run the app; publish the `docs` directory as a static site, or serve it
   locally:

   ```powershell
   python -m http.server 8000 --directory docs
   ```

   Then open `http://localhost:8000/` in the browser.
2. Turn on the controller and GP-5, click **Connect**, and select `GP5 Proxy`
   in the Bluetooth chooser. Close other browser connections to the proxy if
   necessary.
3. Expand a group and choose **Preset change** or **Navigate** for each
   visible slot. A navigation slot ends the visible sequence; choose its
   destination group and slot. Avoid navigation-to-navigation destinations.
4. Click **Save** to write the map to controller flash. **Reload** discards
   unsaved edits after confirmation and refreshes the map and preset names.
   Reconnecting also reloads the device map.

On a supported Android phone, use **Install app** when offered by the browser
to install the PWA for easy configuration of preset groups and slots. After a
successful initial load, its service worker caches the app for offline use;
Bluetooth and the powered controller are still required to read or save a map.
The firmware and browser must support the necessary BLE MTU: at least 135 for
the map and 215 for the preset-name responses.

The app also shows the current preset and can display Android notifications
after **Enable notifications** is tapped and permission is granted. Connect
the proxy and leave the app running; the first confirmed preset establishes a
baseline, and subsequent confirmed changes trigger notifications. A preset
index is shown when its name is unavailable. The GP-5 must be ready, and the
proxy's single browser/display client slot cannot be shared with the OLED
display. Reload names after a pedal disconnect or restart.

This is best effort, not a background BLE service: Android or the browser may
suspend the page or disconnect Bluetooth when the screen is locked, and
changes during suspension can be missed. The service worker cannot listen to
Bluetooth by itself. Lock-screen visibility also depends on Android's
notification settings. Monitoring polls pedal diagnostics every two seconds
while active and may increase battery use. Reconnect if the link is lost.
As with the OLED display, command echoes trigger a fresh query rather than
being treated as confirmation; delayed responses and lost notifications can
still affect ordering. Hardware validation is needed for controller and
pedal changes.

To back up or transfer a map from the original controller, use the separate
[map-transfer tool](tools/map-transfer.html); instructions and limitations
are in the [development notes](docs/firmware-notes.md#map-backup-and-transfer).
Back up the original before writing to either device.

## Build and flash

The project uses PlatformIO, Zephyr, and the `supermini` environment defined in
[`platformio.ini`](platformio.ini). Install [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html)
or the PlatformIO VS Code extension. The documented build used Core 6.2.0;
framework dependencies are not fully locked.

From the workspace root on Windows, build and create a UF2:

```powershell
pio run
python "$env:USERPROFILE\.platformio\packages\framework-zephyr\scripts\build\uf2conv.py" .pio\build\supermini\firmware.hex --convert --family 0xada52840 --output .pio\build\supermini\firmware.uf2
```

Adjust the converter path if PlatformIO uses a non-default core directory.
After changing `zephyr/app.overlay`, run `pio run -t clean` before building
to avoid a stale generated device tree. Always regenerate the UF2 after
building: `pio run` alone does not update an existing UF2.

1. Verify the board, wiring, and bootloader first. The tested board reported
   `nRF52840-nicenano`, UF2 0.6.0, and S140 6.1.1. Other clones may differ;
   an SWD probe may be needed for recovery.
2. Connect USB to the board and enter its UF2 bootloader, typically by
   double-pressing reset. Check the mounted bootloader drive and
   `INFO_UF2.TXT`.
3. Copy `.pio\build\supermini\firmware.uf2` to that drive. Do not erase or
   overwrite the SoftDevice, bootloader, or original ESP32 controller.

The current build explicitly enables experimental BLE reboot to UF2. **Any
nearby BLE client that can connect can request a reboot without
authentication.** Set `GP5_REMOTE_UF2_ENABLED=0` in `platformio.ini` and
rebuild for use outside a trusted test environment. USB serial is disabled;
diagnostic logs use SEGGER RTT and require an SWD probe.

### Power consumption

The board's current consumption has not been measured precisely: the available
probe cannot measure currents below 10 mA. The following are **rough
estimates**, not measurements or battery-life guarantees.

The current build disables the application LED and uses 0 dBm radio transmit
power. While looking for the GP-5, it requests active scanning with a
66.875 ms window every 96.875 ms (about 69% duty cycle). Once connected, it
initially requests a 15 ms GP-5 connection interval with zero latency and
stops scanning; it advertises for the PWA at a 1-second interval when no
browser is connected. A PWA connection adds a second BLE link, for which the
firmware requests a 15-30 ms interval. Actual connection parameters, radio
scheduling, and traffic can differ.

Nordic's [nRF52840 specification](https://devzone.nordicsemi.com/cfs-file/__key/support-attachments/beef5d1b77644c448dabff31668f3a47-baf6f1ce0d0c45d6ae1ee7b66c9cd542/nRF52840_5F00_PS_5F00_v1.8.pdf)
lists approximately 4.6 mA peak receive current, 4.8 mA peak transmit current
at 0 dBm, and 0.4 microamp in System OFF at 3 V with no RAM retention. These
are chip figures under specified conditions, **not average board currents**.
For perspective:

- **Scanning:** 4.6 mA multiplied by the requested 69% scan duty cycle is
  about **3.2 mA** of receive current alone, if the full scan windows are
  honored. Active scan transmissions, advertising, processing, and board
  components add to this; concurrent radio activity can change the schedule.
- **Connected to the GP-5:** scanning stops, so average radio current should
  be substantially lower. As an illustrative calculation only, assuming
  0.3-1 ms of radio activity per 15 ms event at roughly 4.7 mA gives about
  **0.09-0.31 mA** averaged over the interval. Actual event durations,
  retransmissions, CPU work, and the optional PWA link are not included.
- **System OFF:** the chip's 0.4 microamp specification is a reference point,
  not a prediction for this board. GPIO wake configuration, RAM retention,
  regulator, charger, LEDs, and leakage can change the total.

These estimates exclude or simplify CPU activity, the 20 ms button-poll loop,
flash writes, regulator efficiency, and other board loads. Measure battery-side
current with a suitable microamp-capable instrument, USB disconnected, in
scanning, connected, and System OFF states before estimating battery life.
