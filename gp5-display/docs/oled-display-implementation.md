# GP-5 remote OLED display: implementation instructions

## Assignment

Implement a separate firmware for a second Super52840 / nRF52840 board with a
0.91-inch, 128 x 32, I2C OLED. It connects as a BLE central to the existing
`GP5 Proxy`, obtains the GP-5's preset names through that proxy, and displays
the current preset name as it changes. The existing guitar controller remains
the proxy and continues to control the pedal.

This is an implementation brief, not a claim that the display or the required
pedal-state protocol has already been tested. Do not overwrite or flash the
existing controller while developing the display.

### Definition of done

- On startup, the display finds the intended proxy, connects, subscribes,
  requests the current preset and names, and displays the current preset name
  once both are available. Show `INITIALIZED` while awaiting the response.
- Guitar-button changes and changes made directly on the pedal are reflected
  without reconnecting when the GP-5 sends the reported response. A display
  connecting after a change obtains the current preset through the query.
- Detected lost links, incomplete name transfers and unknown state are visible;
  known stale data is not presented as current.
- The display recovers automatically after either BLE link drops and after a
  proxy, pedal or display restart. It does not change the pedal preset merely
  to discover the current one.
- Existing guitar controls, map management and browser MIDI behavior continue
  to work. Limitations that cannot be verified must be explicitly reported,
  not silently marked complete.

## Current-preset query and responses

The user reports that the GP-5 sends a preset-change response containing the
current preset number, and that this response is forwarded through
`GP5 Proxy`. Operation `0x43` identifies a preset response in the existing
GP-5 protocol implementation. Use pedal responses as the source of state;
do not reconstruct it solely from commands.

The existing proxy need not expose a new state snapshot:

- The proxy generates a preset-selection packet for guitar actions and sends
  it to the pedal. It does not forward those locally generated commands as
  MIDI notifications to its connected client.
- The proxy forwards pedal notifications to its one connected client, but
  does not interpret or retain preset-change responses as current-preset
  state. It drops forwarded notifications when no client is subscribed. Its
  MIDI read value is last written client data, not a current-preset snapshot.
  A successful write-without-response only means it was queued, not that the
  pedal applied it.
- The configuration API reads/writes the map, not the current selection.
  Selection can change while the pedal is offline, and a map save resets the
  controller selection without necessarily applying it to the pedal.

After MIDI subscription and pedal readiness, write the current-preset query
to the proxy's MIDI characteristic:

```text
80 80 f0 00 07 00 01 00 00 00 02 01 02 04 03 f7
```

These bytes are derived from the `04 03` request payload, type `02`, BLE prefix
and CRC-8 (polynomial `0x07`, initial `0x00`); the packed CRC input is
`01 00 02 12 43`, giving `07`. Send the query after subscribing using write
without response; a successful proxy write is not a pedal acknowledgment. Allow
for a notification arriving before write completion. Use a bounded response
timeout (start with 500 ms) and bounded delayed retries; report failure instead
of inventing an index.

The protocol decoder accepts SysEx starting at offset 0 (`f0`) or offset 2
(`80 80 f0`). Relative to that start, it decodes operation from the low
nibbles at offsets 11 and 12 and preset number from offsets 13 and 14.
Operation `0x43` denotes a preset response. Check lengths before access,
reject non-nibble fields and indexes outside `0..99`, and validate the frame
and applicable response type using captured GP-5 data. Nibble masking and length
checks alone are not sufficient validation. Distinguish name-list frames and
unrelated SysEx from preset responses.

Verify the query and response on hardware through the proxy. Capture bounded
local MIDI traffic for startup queries and changes using the guitar and pedal,
including indexes 0 and 99 and repeated selections. Check whether direct
pedal changes emit a response, and document the actual response framing,
validation and timing. Do not share captures or presets externally without
permission, reset the pedal, or erase presets. A BLE client that logs raw MIDI
notifications or SEGGER RTT can help capture the frames. If a
required path cannot be verified, report that limitation rather than claiming
full completion; do not send speculative or state-changing probes.

## Existing connection constraints

The topology is `display --BLE--> GP5 Proxy --BLE MIDI--> GP-5`. The display
must not connect directly to the pedal. The current proxy configures
`CONFIG_BT_MAX_CONN=2`: one central link to the pedal and **one** peripheral
link to a browser or display. It advertises only when that client slot is free.
For the first implementation, retain this limit: disconnect the display to
use the PWA, then reconnect it afterward. The display must keep scanning when
the slot is occupied. Do not promise simultaneous PWA and display access or
change connection counts/notification routing as an incidental workaround.

The controller enters System OFF after 15 minutes without a processed guitar
button action; BLE activity does not keep it awake. The display should show
the proxy as unavailable and retry, not prevent sleep or wake it. A physical
button can wake the controller and also performs its normal action.

`GP5 Proxy` is an unauthenticated name, not a secure identity. Multiple
proxies may exist. Provide a build-time way to select the intended device by
address when its identity is stable; otherwise explicitly report ambiguity
and document the single-proxy assumption. Do not trust a name as proof of
identity or send other control commands. BLE pairing/encryption, if requested
by the peer, must be handled without claiming authenticated access.

## Hardware and separate build

- Confirm the exact OLED controller, I2C address, supply-voltage requirements
  and pin labels from the actual module. Many such modules use SSD1306 at
  `0x3c`, but size alone does not establish controller or address. Do not
  select a driver or assume `0x3c` without verification.
- Connect OLED GND to board GND, OLED VCC to a **verified compatible 3.3 V
  supply**, SDA to a verified free GPIO, and SCL to another verified free GPIO.
  Use the actual Super52840 pinout, not guesses based on another clone. Record
  both header labels and SoC pin numbers in the finished wiring instructions.
  Do not attach I2C signals or pull-ups to 5 V; verify pull-up voltage and
  resistance, existing module pull-ups, current capability, and the board's
  power path before powering up. An I2C scan, if used, only confirms an ACK,
  not controller identity.
- The exact wiring and controller are presently unknown. Make SDA/SCL and
  address easy to change in the display's device-tree overlay. Use Zephyr's
  supported display/I2C driver only after confirming that its binding and
  initialization work for the module and 128 x 32 geometry in the installed
  Zephyr version. Specify the selected binding, bus frequency, required
  properties and any orientation/offset in the resulting README.
- Create an isolated PlatformIO/Zephyr display project, with its own board
  definition, build configuration, application root, overlay, source and README.
  Keep the display's entry point separate from the guitar firmware.
- Document exact build and UF2 conversion commands, output paths, and how to
  select the display board's bootloader volume. Verify its bootloader and
  partition layout independently; regenerate UF2 after every build and clean
  after overlay changes. Do not erase the existing controller, bootloader,
  storage or pedal. Use SWD/RTT for diagnostics if available. Verify battery
  polarity, charging and protection before connecting a battery; USB power is
  preferable for initial development.

### Build baseline

Use PlatformIO Core with `nordicnrf52@11.0.0` and Zephyr. The tested board
target is `promicro_nrf52840/nrf52840/uf2`, but the display board's actual
bootloader and hardware must be verified independently. The following is the
complete custom board definition for a new `supermini` board:

```json
{
  "name": "nRF52840 SuperMini (UF2 S140)",
  "vendor": "Generic",
  "frameworks": ["zephyr"],
  "build": {
    "cpu": "cortex-m4",
    "mcu": "nrf52840",
    "f_cpu": "64000000L",
    "zephyr": { "variant": "promicro_nrf52840/nrf52840/uf2" }
  },
  "upload": {
    "maximum_ram_size": 262144,
    "maximum_size": 1048576,
    "protocol": "custom"
  }
}
```

Place it in the new project's `boards` directory as `supermini.json`, and use
this new project's PlatformIO configuration:

```ini
[platformio]
default_envs = supermini

[env:supermini]
platform = nordicnrf52@11.0.0
board = supermini
framework = zephyr
```

Provide a Zephyr application root and CMake configuration that includes the
display sources, plus the required BLE central, GATT client, I2C, display and
logging options. Configure ATT MTU and ACL buffers for at least 215 bytes; for
example the existing proxy uses L2CAP TX MTU 256 and ACL RX/TX buffers 260.
Confirm the configuration against the installed framework rather than assuming
all driver options are supported. RTT requires an SWD probe; USB serial is not
required.

For the new project, a minimal Zephyr CMake application can use:

```cmake
cmake_minimum_required(VERSION 3.13.1)
include($ENV{ZEPHYR_BASE}/cmake/app/boilerplate.cmake NO_POLICY_SCOPE)
project(gp5_oled_display)
target_sources(app PRIVATE ../src/main.c)
```

Add the other display source files explicitly. As a starting point for the
new project's Zephyr configuration, enable the following and add the verified
OLED driver and any driver-specific options:

```text
CONFIG_GPIO=y
CONFIG_I2C=y
CONFIG_DISPLAY=y
CONFIG_BT=y
CONFIG_BT_CENTRAL=y
CONFIG_BT_GATT_CLIENT=y
CONFIG_BT_MAX_CONN=1
CONFIG_BT_L2CAP_TX_MTU=256
CONFIG_BT_BUF_ACL_RX_SIZE=260
CONFIG_BT_BUF_ACL_TX_SIZE=260
CONFIG_CLOCK_CONTROL_NRF_K32SRC_RC=y
```

From the new project directory on Windows, build and generate a fresh UF2:

```powershell
pio run
python "$env:USERPROFILE\.platformio\packages\framework-zephyr\scripts\build\uf2conv.py" .pio\build\supermini\firmware.hex --convert --family 0xada52840 --output .pio\build\supermini\firmware.uf2
```

Adjust the converter path for a non-default PlatformIO installation. Run
`pio run -t clean` after overlay changes before building. Confirm the
display board's UF2 drive and `INFO_UF2.TXT`, and validate the generated
application address range before copying. The existing controller's tested
bootloader reported `nRF52840-nicenano`, UF2 0.6.0 and S140 6.1.1; the second
board may differ. Never assume that the full flash size in the board metadata
is all available to the application, and retain an SWD recovery path.

## Display session and pedal readiness

Use the existing proxy MIDI service and notifications. Do not add a proxy state
characteristic, replay an old selection, or change the guitar-controller
firmware solely to supply a snapshot. After subscribing and detecting pedal
readiness, display `INITIALIZED`, send the current-preset query and wait for a
valid response. Process responses even while names are loading: retain the
latest index and show it with a loading indicator, then replace it with its
name when available. Ignore unrelated or malformed MIDI frames and never
treat a write acknowledgment as a preset response.

On proxy disconnection or subscription loss, discard the index and names,
show the disconnected state, and reconnect. A new subscription starts again
at `INITIALIZED` and queries the preset. Never restore an old index as the
current preset. The existing proxy can keep its display link while
the pedal disconnects: use its existing read-only diagnostics characteristic
`9c7b1002-6e4d-4f42-9a31-2d5e8b0c7f60` in service
`9c7b1000-6e4d-4f42-9a31-2d5e8b0c7f60` to poll `ready` periodically (for
example every two seconds), and check the pedal-link `mtu` there for the name
transfer. Parse the bounded diagnostic response safely; handle missing,
malformed or failed reads explicitly rather than assuming readiness.
The response is ASCII text with newline-separated fields. Its first lines
contain `phase=<phase>`, then `linked=<0|1> ready=<0|1> ...`, followed by
`security=<n> key_size=<n> mtu=<n>`. Fields later in the report include
handles, packet counters and error codes; their values are not needed for
display state. Parse `ready` and `mtu` by field name, not a fixed byte offset,
limit the buffer (the proxy formats at most 320 bytes), and account for ATT
long reads when necessary. Since the diagnostics are generated on each read,
do not assume multiple fragments form an atomic snapshot; reject incomplete
or inconsistent data and retry.

When a poll reports the pedal offline or a diagnostics read fails, invalidate
the displayed index and names and show the appropriate status. On readiness
return, query the current preset, request names again and show `INITIALIZED`
until a valid response. A response arriving during initial readiness checking or name loading
must not be lost: retain the latest valid response in bounded session-local
state until readiness is established, and discard it if a subsequent diagnostic
reports offline or fails. Serialize state transitions and handle the
readiness/read race without attributing old-session responses to a new session.
Polling can miss a brief pedal disconnect and reconnect between reads: document
this limitation and do not claim instantaneous or guaranteed detection. The
proxy's existing notification queue can also drop traffic; report and test
observed behavior instead of promising reliable delivery.

Start the current-preset query before the name-list transfer; wait for its
response or timeout before starting the name exchange, but do not block
handling of preset notifications while waiting for either operation. The query
and change notifications may share operation `0x43`, and no transaction
identifier has been established. Apply valid responses in received
order, but test races between a query response and a preset change on hardware.
Do not assume the responses can be correlated or ordered by generation without
evidence; if delayed responses can overwrite newer state, document that
limitation and investigate a non-mutating resynchronization strategy.

## Preset-name protocol and synchronization

Subscribe to the MIDI characteristic before sending the name-list requests:

- MIDI service: `03b80e5a-ede8-4b33-a751-6ce34ec4c700`.
- MIDI characteristic: `7772e5db-3868-4112-a1a9-f2669d106bf3`, notify and
  write supported by the proxy.
- Write `80 80 f0 00 0e 00 01 00 00 00 02 01 02 04 00 f7`, wait 100 ms,
  then write `80 80 f0 03 05 00 01 00 00 00 02 01 02 02 04 f7`.
  Use write with response if the characteristic supports it; otherwise use
  write without response, and handle errors. A proxy
  GATT write response is not proof that the pedal received the request.
- Name responses are 212 bytes; both pedal-to-proxy and proxy-to-display
  negotiated ATT MTUs must be at least **215**. Configure the display BLE
  buffers and request an adequate MTU, check the negotiated value, and report
  a clear error if insufficient. A larger requested MTU does not guarantee
  the peer will negotiate it.
- Require length 212, `f0` at byte 2,
  `f7` at byte 211 and bytes 5/6 equal to `01 05`; bytes 7/8 are nibbles
  giving a block number multiplied by five, with first index at most 95.
  Each block contains five names; each name uses ten decoded bytes from
  nibble pairs starting at byte `23 + slot * 40`, advancing two encoded bytes
  per character. Check each nibble is `0..15`, stop at NUL and trim spaces.
  The 40-byte slot stride is intentional; do not assume the decoded names
  occupy contiguous encoded bytes. Never read beyond the frame.
- Track the 100 indexes with a bitmap; handle duplicate and out-of-order
  blocks without counting duplicates twice. A 16-byte end marker has bytes
  5..8 equal to `01 05 01 04` and ends with `f7`; it is not proof that all
  names arrived. Bound the transfer, using a 12-second timeout as an initial
  value, and report missing
  indexes; retry with a bounded delay/backoff rather than displaying incomplete
  data as complete. Reset the collector on proxy disconnect or detected pedal
  readiness loss. Cap retries
  and continue automatic recovery without a tight loop.
- Refresh the complete list on a new proxy session or after the pedal becomes
  ready again. Invalidate old names during refresh; preset names may have
  changed while disconnected. Do not persist a name cache in flash for the
  first version. If a valid current index is known but its name is unavailable
  or empty, show its index and an explicit names-unavailable/loading state.
  Sanitize control/non-renderable characters for the display without changing
  the underlying index association.

The proxy currently uses a bounded notification queue, so test the full
20-frame burst on both links, not just parsing synthetic data. Do not silently
drop frames or change the browser name-request behavior.

## Display behavior and execution model

Use a small nonblocking state machine: searching for proxy, connecting and
discovering, subscribing, waiting for pedal, loading names, initialized and
awaiting the query response, displaying a preset, and error/retrying. Zephyr BLE
callbacks should copy bounded data and schedule processing; rendering and retries belong in application work, not
callbacks. Cancel timers and discard stale work with a connection generation
when links change. Check all BLE, driver and I2C return codes and log failures
via RTT when available. An OLED failure must not cause unchecked retry loops.

Suggested screen layout, adapted to the verified font and available pixels:

- Small status line: `SEARCHING`, `CONNECTING`, `PEDAL OFFLINE`,
  `LOADING 42/100`, or `NAMES ERROR`. Once subscribed and the pedal is ready,
  show `INITIALIZED` until a valid current-preset response is received.
- Large, readable preset name and a small zero-based index when known. Fit
  within 128 x 32; define a deterministic truncation or scrolling policy and
  ensure the entire screen is cleared when content changes. Avoid flicker and
  unnecessary I2C writes; refresh only when displayed content changes.
- On loss of proxy or detected pedal readiness, clear the old name. Never
  display a guessed or last-commanded preset as the current preset.

The display sends only the established name and current-preset requests. It must not
write the configuration map, switch presets, reboot the proxy, or keep the
controller awake.

## Validation and handoff

Add focused portable tests for name decoding (bounds, invalid nibbles,
duplicate/out-of-order and missing blocks, NUL/empty names), verified
preset-response parsing, diagnostics and readiness races, link-generation
invalidation, timeout and retry behavior. Test a response during name loading,
disconnect during name transfer, and queued old-session work. Verify query
packet bytes and CRC, query timeout/retry, and a query response racing a preset
change. Verify `INITIALIZED` remains visible until a valid response and that a
change before connection is recovered by the query. Run these tests and a
clean build of the display project. State any missing toolchain or hardware
coverage.

On real hardware, record the board/controller/address, wiring, negotiated MTU
on each link and observed results:

1. Boot the display before the proxy and pedal, and then in reverse order.
   Verify all status transitions, `INITIALIZED` while awaiting the query
   response, the resulting current name, and all 100 names.
2. Select several presets via each guitar gesture and directly on the pedal,
   including 0 and 99. Verify the OLED against the pedal, including rapid
   successive changes and a display connected after a change: the query
   should recover the current preset without another change.
3. Power-cycle/disconnect each device separately; verify stale state is
   cleared on detected disconnect, synchronization restarts, and no stale
   preset is presented as current.
   Exercise proxy System OFF and wake using a guitar button.
4. Test PWA occupying the sole client slot, releasing it, using it after
   disconnecting the display, and reconnecting the display. Confirm map
   read/write, name retrieval and normal guitar behavior remain intact.
5. Test insufficient MTU, missing diagnostics, query and name timeouts and
   incomplete burst, unreachable OLED, wrong/absent proxy, and recovery.
   Verify the display never changes presets by itself.

Deliver the display firmware, build/flash and verified wiring instructions,
protocol evidence and test results. Explicitly identify unverified hardware,
remaining limitations and whether the actual-current-preset definition of
done was achieved. Do not label command-only behavior as full completion.
