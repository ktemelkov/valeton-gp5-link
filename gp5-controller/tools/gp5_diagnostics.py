"""Read GP5 Proxy MIDI diagnostics or explicitly request a UF2 reboot."""

import argparse
import asyncio
from datetime import datetime
import platform
import sys

from bleak import BleakClient, BleakScanner
from bleak.backends.device import BLEDevice
from bleak.exc import BleakError

DIAGNOSTIC_UUID = "9c7b1002-6e4d-4f42-9a31-2d5e8b0c7f60"
UF2_UUID = "9c7b1003-6e4d-4f42-9a31-2d5e8b0c7f60"
PROXY_NAME = "GP5 Proxy"


async def find_proxy(address: str | None, timeout: float) -> BLEDevice:
    advertisements = await BleakScanner.discover(timeout=timeout, return_adv=True)
    matches = [
        device
        for device, advertisement in advertisements.values()
        if (
            device.address.casefold() == address.casefold()
            if address
            else (advertisement.local_name or device.name) == PROXY_NAME
        )
    ]
    if not matches:
        raise BleakError(
            "Proxy not found. Close the PWA/browser connection and ensure the "
            "board is awake and advertising."
        )
    if len(matches) != 1:
        candidates = ", ".join(device.address for device in matches)
        raise BleakError(
            f"Multiple proxies found ({candidates}); use --address to select one."
        )
    return matches[0]


async def collect(
    address: str | None, count: int, interval: float, timeout: float, enter_uf2: bool = False
) -> None:
    device = await find_proxy(address, timeout)
    print(f"Connecting to {device.name or PROXY_NAME} ({device.address})", flush=True)
    disconnected = asyncio.Event()
    client = BleakClient(
        device, pair=False, winrt={"use_cached_services": False},
        disconnected_callback=lambda _: disconnected.set(),
    )
    try:
        await asyncio.wait_for(client.connect(), timeout)
        print(
            f"Connected; proxy-link MTU={client.mtu_size} "
            "(not the pedal-link MTU)\nGATT services:",
            flush=True,
        )
        for service in client.services:
            print(f"  {service.uuid} handle=0x{service.handle:04x}")
            for characteristic in service.characteristics:
                print(
                    f"    {characteristic.uuid} handle=0x{characteristic.handle:04x} "
                    f"properties={','.join(characteristic.properties)}"
                )
        if enter_uf2:
            control = client.services.get_characteristic(UF2_UUID)
            if control is None:
                raise BleakError("UF2 reboot is not enabled in the connected firmware.")
            print("Requesting reboot into UF2; this disconnects the proxy.", flush=True)
            await asyncio.wait_for(client.write_gatt_char(control, b"UF2", response=True), timeout)
            print("Reboot request acknowledged. Waiting for disconnect...", flush=True)
            await asyncio.wait_for(disconnected.wait(), timeout)
            print("Disconnected. Check that the expected UF2 bootloader volume appears.", flush=True)
            return
        diagnostic = client.services.get_characteristic(DIAGNOSTIC_UUID)
        if diagnostic is None:
            raise BleakError(
                "Diagnostic characteristic is missing. Flash the diagnostic "
                "firmware and reconnect; the original ESP32 does not expose it."
            )
        for sample in range(count):
            value = await asyncio.wait_for(client.read_gatt_char(diagnostic), timeout)
            print(
                f"\n[{datetime.now().astimezone().isoformat(timespec='seconds')}] "
                f"sample {sample + 1}/{count}\n{value.decode('utf-8', errors='strict')}",
                flush=True,
            )
            if sample + 1 < count:
                await asyncio.sleep(interval)
    finally:
        if client.is_connected:
            await asyncio.wait_for(client.disconnect(), timeout)


def positive_float(value: str) -> float:
    result = float(value)
    if not 0 < result < float("inf"):
        raise argparse.ArgumentTypeError("must be a finite positive number")
    return result


def positive_int(value: str) -> int:
    result = int(value)
    if result <= 0:
        raise argparse.ArgumentTypeError("must be a positive integer")
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--address", help="Select a proxy address if several advertise.")
    parser.add_argument("--count", type=positive_int, default=20, help="Samples (default: 20).")
    parser.add_argument("--interval", type=positive_float, default=2.0,
                        help="Seconds between samples (default: 2).")
    parser.add_argument("--timeout", type=positive_float, default=15.0,
                        help="Scan and operation timeout in seconds (default: 15).")
    parser.add_argument("--enter-uf2", action="store_true",
                        help="Request reboot into UF2 instead of reading diagnostics.")
    args = parser.parse_args()
    print(f"Python {platform.python_version()} on {platform.system()}", flush=True)
    try:
        asyncio.run(collect(args.address, args.count, args.interval, args.timeout, args.enter_uf2))
    except (BleakError, OSError, TimeoutError, UnicodeError) as error:
        print(f"ERROR: {type(error).__name__}: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("Cancelled.", file=sys.stderr)
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
