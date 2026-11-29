# GP-5 SuperMini replacement — experimental development notes

These are historical development and verification notes preserved from the
original project README. They may describe earlier builds or proposed behavior;
consult the [project README](../README.md) and current source for the present
configuration. Commands below are run from the workspace root.

**Experimental firmware:** the user confirmed button actions and combinations,
and live testing retrieved all 100 preset names through the proxy. The UF2
reboot was also verified on this board. Sleep and power consumption remain
unverified; do not treat this as a production release.

The board's bootloader reports `nRF52840-nicenano`, UF2 0.6.0 and
S140 6.1.1. The board is marked `Super52840`, and may differ electrically from
a genuine nice!nano. The proposed build uses PlatformIO `nordicnrf52@11.0.0`
and Zephyr's `promicro_nrf52840/nrf52840/uf2` target. Compatibility with the
installed bootloader and actual board remains to be verified. An LED-enabled
UF2 was copied to the bootloader and application startup has been confirmed by
the user's browser connection. Other hardware behavior remains to be verified.
The installed build resolved PlatformIO Core 6.2.0, Zephyr package 3.40402.0,
GNU Arm package 1.120301.0, CMake 3.21.3, DTC 1.4.7, Ninja 1.9.0, and
srecord 1.164.0. Zephyr module revisions come from the installed framework's
`west.yml`; these dependencies are not yet fully locked or independently
verified for reproducible builds.

The installed module checkouts used in this build reported these Git revisions:
`cmsis_6` `30a859f44ef8ab4dc8f84b03ed586fd16ccf9d74`,
`hal_nordic` `44fd3d44b15cb75f80a25b4679f91d2787e28664`,
`segger` `50892fdbcf2f570e67baa72b8894a66b16946f72`,
`mbedtls` `a3e190fe44c78d1ba67f55979e1257328cc7d0d8`,
`tf-psa-crypto` `dc575a2ddcc8cb16275d24c42a52eaf79ebe2231`, and
`picolibc` `01254932e8e81085817ed61fd858648584ffe37c`.

## Build and experimental flashing

Install PlatformIO Core 6.2.0 or use the PlatformIO VS Code extension. From
this directory, build and convert the HEX to UF2 without connecting a device:

```powershell
pio run
python "$env:USERPROFILE\.platformio\packages\framework-zephyr\scripts\build\uf2conv.py" .pio\build\supermini\firmware.hex --convert --family 0xada52840 --output .pio\build\supermini\firmware.uf2
```

After changing `zephyr/app.overlay`, run `pio run -t clean` before building:
an incremental build can retain the previous generated device tree. Recreate
the UF2 after rebuilding; an existing UF2 is not updated by `pio run`.

For VS Code C/C++ IntelliSense, open the workspace root and run `pio run` once
to generate `.pio/build/supermini/compile_commands.json`. The workspace settings
use that database for Zephyr's compiler flags and generated configuration.
Rebuild after changing the firmware configuration; reload VS Code if IntelliSense
does not refresh.
The shared VS Code settings assume PlatformIO's default `~/.platformio` core
directory. Set the paths locally if using a custom core directory. Automatic
PlatformIO IntelliSense-index rebuilding is disabled because it regenerates
machine-specific VS Code files; manually rebuilding the index can overwrite
the shared configurations.

The converter's `--convert` option only writes the output file, not a device.
The checked build's HEX and every UF2 block fall inside the application
partition: `0x26000` up to but not including `0xec000`. Storage is at
`0xec000..0xf3fff`; the UF2 bootloader starts at `0xf4000`. The UF2 uses
family ID `0xada52840`. These checks do not prove this clone will boot it.

Only after verifying the exact board and wiring, and accepting that an SWD
probe may be needed for recovery, the user may place the board in its UF2
bootloader (typically double reset), confirm the mounted volume's bootloader
identity, and copy `firmware.uf2` to that volume. Do not erase or overwrite the
SoftDevice, bootloader, or existing ESP32.

Configuration and the overlay live in `zephyr`, because PlatformIO uses that
as the Zephyr application root. The LED build switch is in `platformio.ini`.
Diagnostic logging uses SEGGER RTT, requiring an SWD probe; the application
has no USB serial console.

### Optional BLE reboot to UF2

`GP5_REMOTE_UF2_ENABLED` defaults to `0` in the source. This experimental
`platformio.ini` explicitly sets it to `1` for testing. Set it to `0` and
rebuild for production; the reboot characteristic is then absent.

**When enabled, any nearby BLE client that can connect can reboot the board
into UF2. There is no authentication or physical confirmation.** This can
interrupt operation and, with USB access, allow firmware replacement. The
user explicitly accepted this risk for testing; do not enable it in an
untrusted environment.

With the feature-enabled firmware running and USB connected, disconnect other
clients, then run `python .\tools\gp5_diagnostics.py --enter-uf2`. A successful
GATT write acknowledges the request; it does not prove that the bootloader
started. Check the `NICENANO` volume and its `INFO_UF2.TXT` before copying a
validated UF2. A one-second delayed reboot gives the BLE response time to
arrive; delivery is not guaranteed. Without USB enumeration the Adafruit
0.6.0 bootloader may return to the application after about three seconds.
The installed clone's GPREGRET handoff was tested: the write was acknowledged,
the link disconnected and the expected `NICENANO` volume appeared. Double reset
remains the recovery method if the handoff does not work.

## GP-5 reconnect fix and retest

Earlier builds either stalled during forced pairing or repeatedly disconnected
in CCC discovery. The CCC UUID passed into Zephyr's asynchronous discovery was
a block-scoped temporary; using static storage fixes its lifetime.
On the flashed fix, live diagnostics showed `ready=1`, MIDI value handle `0x0006`,
CCC handle `0x0007`, and MTU 256. A PWA-equivalent BLE request retrieved all
100 valid preset-name frames through the proxy. The user confirmed both buttons,
holds, combinations and LED toggling. The pedal accepted an unencrypted link.

### Browser-readable MIDI diagnostics (no SWD probe required)

The firmware adds a read-only characteristic
`9c7b1002-6e4d-4f42-9a31-2d5e8b0c7f60` to the existing configuration service.
It does not modify the map protocol or MIDI payloads.
After flashing this build, close the mobile PWA connection, connect through
`tools/map-transfer.html`, and click **Read pedal diagnostics**. Copy the report
before and after pressing a button. Reading diagnostics does not write presets.
Disconnect and reconnect the browser if it cached the older service layout.

Alternatively, collect directly from a Windows/Linux/macOS computer with Python
3.10 or newer and a BLE adapter:

```powershell
python -m pip install -r .\tools\requirements.txt
python .\tools\gp5_diagnostics.py
```

Close the PWA/browser connection first so the proxy can advertise. The script
lists GATT services and reads 20 diagnostic snapshots at two-second intervals.
By default it does not pair, write characteristics, or change presets. The
explicit `--enter-uf2` option writes the reboot command. If multiple proxies
are found, select one with `--address`; use `--count`, `--interval`, and `--timeout`
to adjust the bounded capture. Output goes to the terminal; redirect it to a file
if desired. Bleak is pinned to 3.0.2. Run mocked collector tests with
`python -m unittest discover -s .\test -p gp5_diagnostics_tests.py`.

An earlier collector capture showed the forced-pairing attempt stuck at security
level 1 with error 9 (Zephyr's unspecified security failure) and local disconnect
`0x16`; its underlying SMP failure was not determined. The current reference-like
on-demand sequence reaches MIDI readiness without pairing; it does not prove that
forced pairing would succeed.

`phase` identifies pairing, MTU exchange, service/characteristic/CCC discovery,
subscription, or readiness. `ready=0` means MIDI forwarding is gated, even if
the pedal indicator shows a BLE connection. Button navigation remains available.
`boot_to_ready_ms` reports milliseconds from entry to `main()` until the first
successful MIDI subscription; it is `-1` until MIDI becomes ready.
`wake_mask` records the GPIO port 0 button latches captured on System OFF wake.
`sent` and `received` count successfully queued pedal writes and incoming pedal
notifications since boot; they are not acknowledgments that the pedal applied a
preset. `last_error` and `disconnect` retain the most recent error and pedal
disconnect reason. The original ESP32 firmware does not support this characteristic.

Each pedal connection stops scanning and clears **only the pedal's local keys**
before initiating the link, without disconnecting the browser. Reconnects repeat
this sequence without a fixed pre-connection delay.

The previous candidate forced pairing before discovery; the live capture showed
it stalled and retried. The candidate now starts MTU exchange and discovery
first, matching the ESP32's on-demand security sequence. Zephyr still initiates
pairing when the pedal requests it or an ATT operation requires encryption.
**With the user's approval, MIDI may be used unencrypted if the pedal permits
it**, unlike the preceding candidate. Secure Connections remains supported,
legacy pairing remains permitted, and the no-input/no-output, non-bonding
policy and 16-byte minimum encryption key are unchanged. Neither configuration
provides MITM authentication. Actual pedal compatibility requires retesting.

The initial connection already requests a 15 ms interval, zero latency and a
2 s supervision timeout; the redundant immediate parameter update was removed.
ATT security-error retries are explicitly enabled. Pairing failure is logged;
failed discovery or subscription still disconnects and retries.

To retest:

1. Build and regenerate the UF2 using the commands above, then flash that new
   file yourself. Do not erase the storage, SoftDevice or bootloader.
2. Close other pedal apps and turn off the ESP32 controller so they cannot take
   the pedal's connection. Power-cycle the GP-5 and replacement.
3. Confirm the pedal indicator stays connected, exercise preset changes, then
   connect the browser and check that reading the map still works.
4. Power-cycle just the pedal and verify reconnection while the browser stays
   connected. Repeat with a board reset.

If it still drops, capture SEGGER RTT from boot through a reconnect with an SWD
probe. Logs now identify the link, encryption level/key size, discovery stage,
and hexadecimal disconnect reason. Useful reasons include `0x05` authentication
failure, `0x06` missing key, `0x08` supervision timeout, `0x13` remote disconnect
and `0x16` local disconnect. Include the preceding stage/error lines; the
indicator alone cannot distinguish these failures. Do not factory-reset the
pedal or erase presets to diagnose this.

## Compatibility limitations

- The replacement has a different Bluetooth identity and cannot reuse ESP32
  bonds or NVS data. If a valid factory identity address is unavailable, the
  stack can generate one that may change after reboot; verify this board.
- The reference source ultimately disables bonding globally and advertises
  Secure Connections support. The candidate disables bonding and allows Secure
  Connections and legacy pairing. It has no passkey-entry or numeric-confirm
  callbacks; a peer that requires the original's automatic passkey/confirmation
  behavior may fail to pair. Actual security negotiation has not been tested.
  Do not treat either configuration as authenticated access control.
- The source-derived advertisement is `GP5 Proxy` with `0x0808` in the
  primary packet and the MIDI UUID in the scan response. The GAP device name
  is configured empty, matching the reference's apparent initialization order.
  Actual over-the-air behavior needs comparison on hardware.
- Scanning requires the exact complete name and MIDI service across a current
  advertisement and its scan response. The candidate caches at most eight
  addresses for five seconds, so crowded or unusually slow advertising may
  behave differently from the ESP32 scanner.
- MIDI writes have no retry, as in the reference. Notifications use a bounded
  32-item FIFO, MTU checks, subscription invalidation and expiry, with a
  separate workqueue. Configuration writes are queued for flash processing,
  so timing and overload behavior can differ from the synchronous ESP32 code.
- The candidate uses the nRF low-frequency RC oscillator and 0 dBm default
  radio power. Range, power use and timing can differ from the ESP32.

The original ESP32 firmware's saved map must be read from its configuration
characteristic and transferred to the new device. The transfer page below has
only been exercised with a mock, not with hardware. Do not erase the ESP32.

## Proposed wiring (unverified)

Connect a normally-open top switch between D0 (P0.02) and GND, and a
normally-open bottom switch between D1 (P0.03) and GND. Both inputs use
internal pull-ups. These assignments follow the supplied board pinout and
must be verified on the actual board.

The onboard red LED is assigned to P0.26 according to that pinout; no external
LED wiring is needed. Its active-low polarity remains unverified. LED toggling
is enabled by the `GP5_LED_ENABLED=1` build flag: it toggles on each processed
button action and turns off before sleep. Verify that a high level turns it
off. The pinout identifies P0.06 as the blue LED and P0.30 as the green LED.

## Intended behavior

- The top switch advances the preset, the bottom switch advances the group.
  Holding bottom or top selects extended group 1 or 2 respectively. Releasing
  top while holding bottom selects group 3; releasing bottom while holding top
  selects group 4. Debounce is 35 ms and hold is strictly over 1300 ms.
- The proxy scans for the connectable `GP-5 BLE Kalin` MIDI service and
  exposes the `GP5 Proxy` MIDI and configuration services. The same 100
  preset packets and 128-byte map format are used as on the ESP32.
- After 15 minutes without a processed button release or hold, it disconnects,
  saves the current group and slot, arms both switches as active-low System OFF
  wake sources, and powers off. Wake restores the saved selection and map.
  An unexpected power loss before sleep restores the previously saved selection.
  On each GP-5 MIDI connection the proxy applies the current selected preset.
  A button that wakes the controller also performs its normal action once.
  Hold timing starts when the application initializes, after the bootloader,
  so a wake-up hold may need to be longer than a hold while already awake.
  BLE activity does not reset the inactivity timeout.

## Map backup and transfer

After testing the candidate, serve this project directory on
localhost, for example `python -m http.server 8000`, and open
`http://localhost:8000/tools/map-transfer.html` in a browser with Web Bluetooth
support. Connect to the original controller and download the map first. After
disconnecting from the original, connect to the replacement, select the
saved file, and write it. The page asks for confirmation, then reads the map
back for byte-by-byte verification. Both devices advertise as `GP5 Proxy`, so
ensure you have selected the intended device before writing.

The browser and connection must support the required MTU (at least 135); errors
and response timeouts are reported. This page runs locally and makes no network
requests for map data. Do not import a map into either controller without a
backup. Zephyr and ESP NVS formats differ, so do not copy raw flash sectors.

## Battery safety

The current intended supply is the existing 500 mAh LiPo. Confirm the clone's
actual battery polarity, charging circuit, charge current, protection and
voltage range before connection.

**Never connect a non-rechargeable coin cell to the board's LiPo charging
input, and never rely on firmware to prevent charging.** A coin-cell conversion
requires a verified physical circuit that prevents any charging or reverse
current into the cell, including while USB is connected. The supply voltage,
regulation, polarity, and peak BLE current also need validation against the
actual board and cell datasheets. The clone's exact circuit is unverified, so
no component-removal or wiring instructions can safely be given yet.

## Current verification

Host-side tests cover preset navigation, protocol errors, save failure,
packet generation, button timing, combinations and suppression. With WSL and
GCC installed, run:

```powershell
powershell -NoProfile -File .\test\run-host-tests.ps1
node --test .\test\map_transfer_tests.cjs
```

Pass `-ReferenceHeader <path-to-gp5.h>` to compare all 100 generated packets
against the original source table. The map-transfer tests use mocked Bluetooth.
Neither establishes radio, power, or hardware behavior.
The asynchronous key-clearing/pairing sequence is target-build checked but is
not exercised by these portable tests; use the reconnect retest above.

## Hardware acceptance checklist (partially exercised by the user)

- Verify this clone's schematic and header-to-SoC pin mapping; check switch
  polarity, internal pull-ups, LED polarity and USB/battery power paths.
- Verify each button's debounce, short press, long press, both combinations,
  startup while held and behavior while the GP-5 is disconnected.
- Compare advertisement bytes and GATT discovery with the original, including
  device name, permissions, properties, CCCDs, identity and pairing behavior.
- Exercise simultaneous GP-5 and controller links, reconnects, write-without-
  response, 100 preset packets, the 20-packet preset-name burst, both MTU
  boundaries, queue pressure and subscription changes.
- Transfer the existing 128-byte map, compare it byte-for-byte, test invalid
  requests and failed writes, and verify persistence after reset and power loss.
- Check the 15-minute inactivity timeout, sleep entry with buttons held, wake
  from each button, reboot behavior, reconnection and repeated sleep cycles.
- Measure battery current in scanning, connected idle, active traffic and
  System OFF; test LED enabled and disabled. Measure response latency and
  confirm the expected battery life from measured current rather than estimates.
