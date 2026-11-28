import contextlib
import importlib.util
import io
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, patch

from bleak.exc import BleakError

spec = importlib.util.spec_from_file_location(
    "gp5_diagnostics", Path(__file__).resolve().parents[1] / "tools" / "gp5_diagnostics.py"
)
assert spec is not None and spec.loader is not None
diagnostics = importlib.util.module_from_spec(spec)
spec.loader.exec_module(diagnostics)


class DiagnosticsTests(unittest.IsolatedAsyncioTestCase):
    async def test_refuses_ambiguous_proxy_and_allows_explicit_selection(self):
        first = SimpleNamespace(address="AA:01", name="GP5 Proxy")
        second = SimpleNamespace(address="AA:02", name="GP5 Proxy")
        advertisement = SimpleNamespace(local_name="GP5 Proxy")
        with patch.object(diagnostics.BleakScanner, "discover", AsyncMock(return_value={
            "AA:01": (first, advertisement), "AA:02": (second, advertisement)
        })):
            with self.assertRaisesRegex(BleakError, "Multiple proxies"):
                await diagnostics.find_proxy(None, 1)
            self.assertIs(await diagnostics.find_proxy("aa:02", 1), second)

    async def test_finds_proxy_when_only_device_name_is_available(self):
        device = SimpleNamespace(address="AA:01", name="GP5 Proxy")
        advertisement = SimpleNamespace(local_name=None)
        with patch.object(diagnostics.BleakScanner, "discover", AsyncMock(
            return_value={"AA:01": (device, advertisement)}
        )):
            self.assertIs(await diagnostics.find_proxy(None, 1), device)

    async def test_reads_without_writes_and_disconnects(self):
        characteristic = object()
        services = unittest.mock.MagicMock()
        services.get_characteristic.return_value = characteristic
        client = SimpleNamespace(
            connect=AsyncMock(), disconnect=AsyncMock(), read_gatt_char=AsyncMock(
                return_value=b"phase=pairing\nlinked=1 ready=0\n"
            ), services=services, mtu_size=256, is_connected=True,
        )
        device = SimpleNamespace(name="GP5 Proxy", address="AA:01")
        with patch.object(diagnostics, "find_proxy", AsyncMock(return_value=device)), \
                patch.object(diagnostics, "BleakClient", return_value=client) as factory, \
                contextlib.redirect_stdout(io.StringIO()) as output:
            await diagnostics.collect(None, 2, 0.001, 1)
        self.assertIn("phase=pairing", output.getvalue())
        self.assertEqual(client.read_gatt_char.await_count, 2)
        client.disconnect.assert_awaited_once()
        self.assertFalse(factory.call_args.kwargs["pair"])

    async def test_missing_diagnostics_is_error_and_disconnects(self):
        services = unittest.mock.MagicMock()
        services.get_characteristic.return_value = None
        client = SimpleNamespace(connect=AsyncMock(), disconnect=AsyncMock(),
                                 services=services, mtu_size=256, is_connected=True)
        device = SimpleNamespace(name="GP5 Proxy", address="AA:01")
        with patch.object(diagnostics, "find_proxy", AsyncMock(return_value=device)), \
                patch.object(diagnostics, "BleakClient", return_value=client), \
                contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(BleakError, "missing"):
                await diagnostics.collect(None, 1, 1, 1)
        client.disconnect.assert_awaited_once()

    async def test_uf2_request_is_explicit_and_acknowledged(self):
        control = object()
        services = unittest.mock.MagicMock()
        services.get_characteristic.return_value = control
        client = SimpleNamespace(connect=AsyncMock(), disconnect=AsyncMock(),
                                 services=services, mtu_size=256, is_connected=True)
        device = SimpleNamespace(name="GP5 Proxy", address="AA:01")

        def make_client(*args, **kwargs):
            async def write(*write_args, **write_kwargs):
                kwargs["disconnected_callback"](client)
            client.write_gatt_char = AsyncMock(side_effect=write)
            return client

        with patch.object(diagnostics, "find_proxy", AsyncMock(return_value=device)), \
                patch.object(diagnostics, "BleakClient", side_effect=make_client), \
                contextlib.redirect_stdout(io.StringIO()) as output:
            await diagnostics.collect(None, 1, 1, 1, enter_uf2=True)
        client.write_gatt_char.assert_awaited_once_with(control, b"UF2", response=True)
        self.assertIn("request acknowledged", output.getvalue())

    async def test_disabled_uf2_is_reported_without_writing(self):
        services = unittest.mock.MagicMock()
        services.get_characteristic.return_value = None
        client = SimpleNamespace(connect=AsyncMock(), disconnect=AsyncMock(),
                                 write_gatt_char=AsyncMock(), services=services,
                                 mtu_size=256, is_connected=True)
        device = SimpleNamespace(name="GP5 Proxy", address="AA:01")
        with patch.object(diagnostics, "find_proxy", AsyncMock(return_value=device)), \
                patch.object(diagnostics, "BleakClient", return_value=client), \
                contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(BleakError, "not enabled"):
                await diagnostics.collect(None, 1, 1, 1, enter_uf2=True)
        client.write_gatt_char.assert_not_awaited()


if __name__ == "__main__":
    unittest.main()
