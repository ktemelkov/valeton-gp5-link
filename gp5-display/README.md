# GP-5 OLED display firmware

This is a separate PlatformIO/Zephyr application for an nRF52840 Nice!Nano
display board. It acts only as a BLE central to `GP5 Proxy`; it never connects
directly to the pedal and sends only the documented current-preset query and
preset-name requests.

## OLED hardware configuration

The initial configuration uses the supplied hardware details: an SSD1306
128 x 32 module at I2C address `0x3c`, 100 kHz bus speed, SDA on P0.04, and SCL
on P0.05. The overlay selects Zephyr's SSD1306 driver and `zephyr,display`.
The pin mapping is based on the provided board information; verify the module
power input and I2C pull-up voltage before connecting it. Never put 5 V on SDA
or SCL.

If the display does not respond at `0x3c`, scan the bus for `0x3d` and confirm
the controller and 128 x 32 geometry with the board or module seller before
changing `reg` in the overlay. USB power is preferred for initial work; verify
battery polarity, charging, and protection separately.

| Signal | Current detail |
|---|---|
| GND | Not supplied |
| VCC | Supply voltage and pull-ups still need verification |
| SDA | P0.04 |
| SCL | P0.05 |
| OLED controller / geometry / initial address | SSD1306 / 128 x 32 / `0x3c` |

## Build

Use PlatformIO Core 6.x and the pinned Nordic platform from this directory:

```powershell
pio run
```

In the current development environment, PlatformIO configures the Zephyr
build, then its SCons wrapper exits with an `AttributeError` while appending the
`tfpsacrypto` library (`SCons.Node.FS.File` has no `insert`). The generated
Ninja build is usable as a workaround after PlatformIO has created
`.pio\build\nice_nano`:

```powershell
& "$env:USERPROFILE\.platformio\packages\tool-ninja\ninja.exe" -C .pio\build\nice_nano
```

This project was compiled with the generated Ninja build; the wrapper issue is
an installed PlatformIO/SCons integration problem, not a Zephyr compiler
diagnostic. After changing any overlay, clean and regenerate with the Zephyr
environment set for CMake's regeneration step:

```powershell
$env:ZEPHYR_BASE = "$env:USERPROFILE\.platformio\packages\framework-zephyr"
$ninja = "$env:USERPROFILE\.platformio\packages\tool-ninja\ninja.exe"
& $ninja -C .pio\build\nice_nano -t clean
& $ninja -C .pio\build\nice_nano
```

The Zephyr ELF and HEX are generated under
`.pio\build\nice_nano\zephyr\`. PlatformIO's Zephyr conversion step writes
`.pio\build\nice_nano\zephyr\zephyr.uf2`. The installed Zephyr converter can
also generate a fresh UF2 explicitly:

```powershell
python "$env:USERPROFILE\.platformio\packages\framework-zephyr\scripts\build\uf2conv.py" `
  .pio\build\nice_nano\zephyr\zephyr.hex --convert --family 0x239a00b3 `
  --output .pio\build\nice_nano\zephyr\firmware.uf2
```

Regenerate the UF2 after every build. The current target build reported an
application start address of `0x26000`. The Nice!Nano bootloader reports
SoftDevice S140 6.1.1 and UF2 family ID `0x239a00b3`; use the converted
`firmware.uf2` with that family ID, not the generic-family `zephyr.uf2`.
The Zephyr board alias uses the `promicro_nrf52840/nrf52840/uf2` S140 v6
partition layout, which matches the attached bootloader's current UF2 address
ranges.

## Selecting a proxy

The scanner requires both the exact complete advertised name `GP5 Proxy` and
the MIDI service UUID. They may occur in the connectable advertisement and its
scan response in either order; a scan response must follow a recent connectable
advertisement from the same address and address type. MIDI service alone is
not enough, so the display keeps scanning when only the pedal is available.
With no address configured, it waits briefly to collect candidates and refuses
to connect if it sees more than one. This assumes exactly one `GP5 Proxy` is
in range. The advertised name and service are not authenticated identity; a
device impersonating them can still be selected. If the intended proxy has a
stable address, add build flags in `platformio.ini`:

```ini
build_flags =
    -DGP5_PROXY_ADDRESS=\"AA:BB:CC:DD:EE:FF\"
    -DGP5_PROXY_ADDRESS_TYPE=\"public\"
```

Use the correct BLE address type (`public` or `random`). Address selection
reduces ambiguity but does not provide authentication. SMP is enabled for
peer-requested link security, bonding is disabled, and security callbacks are
logged without claiming trusted identity.

The proxy allows one connected display/browser client at a time. Disconnect
the display before using the PWA, then reconnect it. The display keeps scanning
while the proxy's client slot is occupied. Proxy System OFF is not prevented;
the display reports the pedal unavailable and retries.

## Protocol and behavior

- After MIDI subscription, the display reads the existing diagnostics
  characteristic twice and accepts readiness only when both bounded,
  complete reports agree on `linked`, `ready`, and pedal MTU. It polls every
  two seconds. A brief pedal offline/online interval between polls can be
  missed.
- At readiness, it sends the specified current-preset query, waits for a
  response (500 ms initial deadline, at most three writes), then requests the
  name list. Names are accepted only after complete 212-byte frames with
  nibble bounds, block bounds and the documented 40-byte slot stride. The
  16-byte end marker is not treated as proof of completion. Collection handles
  duplicate/out-of-order blocks and retries incomplete transfers up to three
  times.
- The preset-response parser checks packet shape and CRC-8 against locally
  captured current-query and direct-pedal-change responses. The observed
  guitar-controller preset commands were echoed but were not pedal state
  confirmations. After a validated echo, the display clears its current index
  and sends a fresh read-only query after a 250 ms quiet period; rapid echoes
  restart the delay. It never uses the echoed command as the current preset.
  The refresh timing and other indexes still need hardware validation.
- Notifications are processed in received order. The protocol provides no
  established transaction identifier, so a delayed query response may still
  overwrite a newer change. The proxy also has a bounded notification queue.
  Neither ordering nor loss behavior has been verified on hardware.
- On proxy disconnection, detected pedal offline, or diagnostic failure, the
  current index and name list are invalidated. No last-commanded preset is
  used as current state.
- During initialization and errors, the screen reports scan, connection,
  readiness, query, MTU and name-loading/error states. Once ready, it shows
  only the preset name. A controller change replaces the name with three
  blinking dots while confirmation is pending; a direct pedal response updates
  the name immediately. The dots blink at 400 ms on/off intervals; a failed
  query shows an error instead. Names are centered, uppercased and truncated
  to fit.

## Portable tests and remaining validation

The protocol test executable has no Zephyr or hardware dependency:

```powershell
cmake -S test -B test\build
cmake --build test\build
.\test\build\gp5_protocol_tests.exe
```

It covers the query bytes, strict preset-frame/CRC checks, name-frame bounds,
invalid nibbles, NUL/empty names, duplicate and out-of-order blocks, missing
indexes, the end marker, diagnostics completeness/consistency, pending
responses during readiness, offline and stale-generation invalidation,
bounded retry deadlines, and display sanitization.
Scan tests cover connectable advertisements and matching scan responses,
including address type, expiration, and timestamp wraparound. Presentation
tests cover initialization/error priority, name display, blink timing and timer
wraparound.

Still required before release:

1. Verify the OLED module, wiring, controller driver, orientation/offset and
   operation on the actual display board.
2. Verify its bootloader volume and `INFO_UF2.TXT`, application flash range,
   and SWD recovery path independently. Do not flash or erase the existing
   guitar controller.
3. Capture the GP-5 query/response and full name burst locally through the
   proxy. Test indexes 0 and 99, direct pedal changes, repeated/rapid changes,
   query/change races, and both negotiated MTUs (at least 215).
4. Exercise each device restart/link loss, PWA slot contention, proxy System
   OFF/wake, missing diagnostics, timeouts, incomplete bursts, wrong proxy,
   and OLED/I2C failure. Confirm normal guitar and browser map behavior.

The OLED displayed `SEARCHING` on the target, and local proxy captures
confirmed query and direct-change response formats. The previous display
layout was observed following controller and pedal changes. The new
presentation, full BLE behavior, power, battery, wiring, and recovery validation
remain incomplete.
