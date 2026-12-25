"""Live WinRT BLE HID-over-GATT (0x1812) mouse pairing test for iOS.

Publishes:
  - 0x1812 Human Interface Device Service:
      * 0x2A4A HID Information (READ)
      * 0x2A4B Report Map (READ, offset-aware)
      * 0x2A4C HID Control Point (WRITE_WITHOUT_RESPONSE)
      * 0x2A4E Protocol Mode (READ | WRITE_WITHOUT_RESPONSE)
      * 0x2A4D Input Report (READ | NOTIFY) + 0x2908 Report Reference [1, 1]
  - 0x180F Battery Service:
      * 0x2A19 Battery Level (READ | NOTIFY)

Logs every GATT event (ReadRequested, WriteRequested, SubscribedClientsChanged,
AdvertisementStatusChanged) and ONLY begins sending circular mouse deltas once
a client subscribes to 0x2A4D notifications.

Run inside the project-local uv venv:
    .venv\\Scripts\\python.exe tools\\hid-probe\\winrt_hogp_mouse_test.py
"""

from __future__ import annotations

import argparse
import asyncio
from datetime import datetime
import math
import os
import socket
import struct
import sys
import uuid

from winrt.windows.devices.bluetooth import BluetoothAdapter
from winrt.windows.devices.bluetooth.genericattributeprofile import (
    GattCharacteristicProperties,
    GattLocalCharacteristic,
    GattLocalCharacteristicParameters,
    GattLocalDescriptorParameters,
    GattProtectionLevel,
    GattServiceProvider,
    GattServiceProviderAdvertisingParameters,
    GattWriteOption,
)
from winrt.windows.devices.radios import Radio
from winrt.windows.storage.streams import DataReader, DataWriter


# Bluetooth SIG UUIDs
UUID_HID_SERVICE = uuid.UUID("00001812-0000-1000-8000-00805f9b34fb")
UUID_HID_INFO = uuid.UUID("00002a4a-0000-1000-8000-00805f9b34fb")
UUID_REPORT_MAP = uuid.UUID("00002a4b-0000-1000-8000-00805f9b34fb")
UUID_HID_CONTROL_POINT = uuid.UUID("00002a4c-0000-1000-8000-00805f9b34fb")
UUID_REPORT = uuid.UUID("00002a4d-0000-1000-8000-00805f9b34fb")
UUID_PROTOCOL_MODE = uuid.UUID("00002a4e-0000-1000-8000-00805f9b34fb")
UUID_REPORT_REFERENCE = uuid.UUID("00002908-0000-1000-8000-00805f9b34fb")

UUID_BATTERY_SERVICE = uuid.UUID("0000180f-0000-1000-8000-00805f9b34fb")
UUID_BATTERY_LEVEL = uuid.UUID("00002a19-0000-1000-8000-00805f9b34fb")

# Standard HID Mouse Report Map with Report ID = 1
# Report format (4 bytes, excluding Report ID header carried by 0x2908):
#   byte 0: buttons (bit0=left, bit1=right, bit2=middle, bits3..7=pad)
#   byte 1: relative X (-127..127)
#   byte 2: relative Y (-127..127)
#   byte 3: relative Wheel (-127..127)
MOUSE_REPORT_ID = 1
MOUSE_REPORT_MAP = bytes([
    0x05, 0x01,        # Usage Page (Generic Desktop)
    0x09, 0x02,        # Usage (Mouse)
    0xA1, 0x01,        # Collection (Application)
    0x85, MOUSE_REPORT_ID,  # Report ID (1)
    0x09, 0x01,        #   Usage (Pointer)
    0xA1, 0x00,        #   Collection (Physical)
    0x05, 0x09,        #     Usage Page (Button)
    0x19, 0x01,        #     Usage Minimum (Button 1)
    0x29, 0x03,        #     Usage Maximum (Button 3)
    0x15, 0x00,        #     Logical Minimum (0)
    0x25, 0x01,        #     Logical Maximum (1)
    0x95, 0x03,        #     Report Count (3)
    0x75, 0x01,        #     Report Size (1)
    0x81, 0x02,        #     Input (Data, Variable, Absolute)
    0x95, 0x01,        #     Report Count (1)
    0x75, 0x05,        #     Report Size (5)
    0x81, 0x03,        #     Input (Constant)
    0x05, 0x01,        #     Usage Page (Generic Desktop)
    0x09, 0x30,        #     Usage (X)
    0x09, 0x31,        #     Usage (Y)
    0x09, 0x38,        #     Usage (Wheel)
    0x15, 0x81,        #     Logical Minimum (-127)
    0x25, 0x7F,        #     Logical Maximum (127)
    0x75, 0x08,        #     Report Size (8)
    0x95, 0x03,        #     Report Count (3)
    0x81, 0x06,        #     Input (Data, Variable, Relative)
    0xC0,              #   End Collection (Physical)
    0xC0,              # End Collection (Application)
])

# HID Information: bcdHID=1.11 (0x0111 LE), bCountryCode=0, Flags=0x02 (NormallyConnectable)
HID_INFO_VALUE = bytes([0x11, 0x01, 0x00, 0x02])


def log(msg: str) -> None:
    ts = datetime.now().strftime("%H:%M:%S.%f")[:-3]
    print(f"[{ts}] {msg}", flush=True)


def to_ibuffer(data: bytes):
    writer = DataWriter()
    writer.write_bytes(data)
    return writer.detach_buffer()


def from_ibuffer(buf) -> bytes:
    if buf is None or buf.length == 0:
        return b""
    reader = DataReader.from_buffer(buf)
    out = bytearray(buf.length)
    reader.read_bytes(out)
    return bytes(out)


def fmt_session(session) -> str:
    if session is None:
        return "session=None"
    try:
        dev_id = session.device_id.id
    except Exception:
        dev_id = "?"
    try:
        status = session.session_status.name
    except Exception:
        status = "?"
    try:
        pdu = session.max_pdu_size
    except Exception:
        pdu = "?"
    return f"device={dev_id} status={status} max_pdu={pdu}"


def fmt_bt_addr(addr: int) -> str:
    raw = f"{addr:012X}"
    return ":".join(raw[i:i + 2] for i in range(0, 12, 2))


def attach_read_handler(
    loop: asyncio.AbstractEventLoop,
    char: GattLocalCharacteristic,
    name: str,
    value_fn,
):
    async def _handle(args, deferral):
        try:
            req = await args.get_request_async()
            if req is None:
                log(f"READ  {name}: request=None ({fmt_session(args.session)})")
                return
            full = value_fn()
            offset = req.offset
            chunk = full[offset:] if offset <= len(full) else b""
            log(
                f"READ  {name}: offset={offset} req_len={req.length} -> "
                f"responding {len(chunk)}B {chunk.hex()} ({fmt_session(args.session)})"
            )
            req.respond_with_value(to_ibuffer(chunk))
        except Exception as exc:
            log(f"READ  {name} ERROR: {type(exc).__name__}: {exc}")
        finally:
            deferral.complete()

    def _on_read(sender, args):
        deferral = args.get_deferral()
        loop.call_soon_threadsafe(asyncio.create_task, _handle(args, deferral))

    return char.add_read_requested(_on_read)


def attach_write_handler(
    loop: asyncio.AbstractEventLoop,
    char: GattLocalCharacteristic,
    name: str,
    on_write_fn,
):
    async def _handle(args, deferral):
        try:
            req = await args.get_request_async()
            if req is None:
                log(f"WRITE {name}: request=None ({fmt_session(args.session)})")
                return
            data = from_ibuffer(req.value)
            log(
                f"WRITE {name}: option={req.option.name} offset={req.offset} "
                f"data={data.hex()} ({fmt_session(args.session)})"
            )
            on_write_fn(data)
            if req.option == GattWriteOption.WRITE_WITH_RESPONSE:
                req.respond()
        except Exception as exc:
            log(f"WRITE {name} ERROR: {type(exc).__name__}: {exc}")
        finally:
            deferral.complete()

    def _on_write(sender, args):
        deferral = args.get_deferral()
        loop.call_soon_threadsafe(asyncio.create_task, _handle(args, deferral))

    return char.add_write_requested(_on_write)


async def create_char(
    service,
    label: str,
    char_uuid: uuid.UUID,
    props: GattCharacteristicProperties,
    read_prot: GattProtectionLevel,
    write_prot: GattProtectionLevel,
) -> GattLocalCharacteristic:
    params = GattLocalCharacteristicParameters()
    params.characteristic_properties = props
    params.read_protection_level = read_prot
    params.write_protection_level = write_prot
    res = await service.create_characteristic_async(char_uuid, params)
    log(
        f"  char {label} ({str(char_uuid)[4:8].upper()}): "
        f"create={res.error.name} read_prot={read_prot.name} write_prot={write_prot.name}"
    )
    if res.characteristic is None:
        raise RuntimeError(f"Failed to create characteristic {label}: {res.error.name}")
    return res.characteristic


async def run(duration_sec: int, protection_mode: str, radius: float, hz: float) -> int:
    loop = asyncio.get_running_loop()

    radios = await Radio.get_radios_async()
    for r in radios:
        if r.kind.name == "BLUETOOTH":
            log(f"Bluetooth Radio '{r.name}': State={r.state.name}")

    adapter = await BluetoothAdapter.get_default_async()
    if adapter is None:
        log("ERROR: No default BluetoothAdapter found.")
        return 1

    win_name = socket.gethostname()
    comp_name = os.environ.get("COMPUTERNAME", win_name)
    log(f"Windows Bluetooth Device Name to look for on iPhone: '{win_name}' (COMPUTERNAME='{comp_name}')")
    log(f"Adapter Address: {fmt_bt_addr(adapter.bluetooth_address)}")
    log(
        f"IsPeripheralRoleSupported={adapter.is_peripheral_role_supported} "
        f"AreLowEnergySecureConnectionsSupported={adapter.are_low_energy_secure_connections_supported}"
    )

    prot = (
        GattProtectionLevel.ENCRYPTION_REQUIRED
        if protection_mode == "encrypted"
        else GattProtectionLevel.PLAIN
    )
    log(f"Using GATT protection mode: {protection_mode} ({prot.name})")

    # Shared mutable state
    protocol_mode = bytearray([0x01])  # 0x01 = Report Protocol Mode
    last_report = bytearray([0x00, 0x00, 0x00, 0x00])
    battery_level = bytearray([100])
    subscribed_event = asyncio.Event()
    subscriber_count = 0
    tokens: list[tuple[object, object, object]] = []

    # 1. Create Battery Service (0x180F)
    log("Creating Battery Service (0x180F)...")
    bat_res = await GattServiceProvider.create_async(UUID_BATTERY_SERVICE)
    log(f"  0x180F CreateAsync: {bat_res.error.name}")
    bat_provider = bat_res.service_provider
    if bat_provider is not None:
        bat_char = await create_char(
            bat_provider.service,
            "Battery Level",
            UUID_BATTERY_LEVEL,
            GattCharacteristicProperties.READ | GattCharacteristicProperties.NOTIFY,
            GattProtectionLevel.PLAIN,
            GattProtectionLevel.PLAIN,
        )
        t = attach_read_handler(loop, bat_char, "0x2A19 BatteryLevel", lambda: bytes(battery_level))
        tokens.append((bat_char, bat_char.remove_read_requested, t))

        def _on_bat_sub(sender, args):
            n = len(sender.subscribed_clients)
            log(f"SUB   0x2A19 BatteryLevel: SubscribedClientsChanged -> count={n}")

        t_sub = bat_char.add_subscribed_clients_changed(_on_bat_sub)
        tokens.append((bat_char, bat_char.remove_subscribed_clients_changed, t_sub))

    # 2. Create HID Service (0x1812)
    log("Creating HID Service (0x1812)...")
    hid_res = await GattServiceProvider.create_async(UUID_HID_SERVICE)
    log(f"  0x1812 CreateAsync: {hid_res.error.name}")
    hid_provider = hid_res.service_provider
    if hid_provider is None:
        log("FATAL: 0x1812 ServiceProvider is None.")
        return 2

    hid_info_char = await create_char(
        hid_provider.service,
        "HID Information",
        UUID_HID_INFO,
        GattCharacteristicProperties.READ,
        prot,
        GattProtectionLevel.PLAIN,
    )
    report_map_char = await create_char(
        hid_provider.service,
        "Report Map",
        UUID_REPORT_MAP,
        GattCharacteristicProperties.READ,
        prot,
        GattProtectionLevel.PLAIN,
    )
    ctrl_pt_char = await create_char(
        hid_provider.service,
        "HID Control Point",
        UUID_HID_CONTROL_POINT,
        GattCharacteristicProperties.WRITE_WITHOUT_RESPONSE,
        GattProtectionLevel.PLAIN,
        prot,
    )
    proto_mode_char = await create_char(
        hid_provider.service,
        "Protocol Mode",
        UUID_PROTOCOL_MODE,
        GattCharacteristicProperties.READ | GattCharacteristicProperties.WRITE_WITHOUT_RESPONSE,
        prot,
        prot,
    )
    report_char = await create_char(
        hid_provider.service,
        "Input Report",
        UUID_REPORT,
        GattCharacteristicProperties.READ | GattCharacteristicProperties.NOTIFY,
        prot,
        GattProtectionLevel.PLAIN,
    )

    # Create 0x2908 Report Reference descriptor on 0x2A4D: [Report ID=1, Report Type=1 (Input)]
    desc_params = GattLocalDescriptorParameters()
    desc_params.read_protection_level = prot
    desc_params.static_value = to_ibuffer(bytes([MOUSE_REPORT_ID, 0x01]))
    desc_res = await report_char.create_descriptor_async(UUID_REPORT_REFERENCE, desc_params)
    log(f"  desc Report Reference (2908) on 2A4D: create={desc_res.error.name} value=[01, 01]")

    # Wire dynamic Read/Write/Subscribe event loggers
    tokens.append((hid_info_char, hid_info_char.remove_read_requested,
                   attach_read_handler(loop, hid_info_char, "0x2A4A HIDInfo", lambda: HID_INFO_VALUE)))
    tokens.append((report_map_char, report_map_char.remove_read_requested,
                   attach_read_handler(loop, report_map_char, "0x2A4B ReportMap", lambda: MOUSE_REPORT_MAP)))
    tokens.append((report_char, report_char.remove_read_requested,
                   attach_read_handler(loop, report_char, "0x2A4D InputReport", lambda: bytes(last_report))))
    tokens.append((proto_mode_char, proto_mode_char.remove_read_requested,
                   attach_read_handler(loop, proto_mode_char, "0x2A4E ProtocolMode", lambda: bytes(protocol_mode))))

    def _on_ctrl_pt(data: bytes):
        meaning = {0x00: "Suspend", 0x01: "Exit Suspend"}.get(data[0], "Unknown") if data else "Empty"
        log(f"  -> 0x2A4C ControlPoint meaning: {meaning}")

    def _on_proto_mode(data: bytes):
        if data:
            protocol_mode[0] = data[0]
            meaning = {0x00: "Boot", 0x01: "Report"}.get(data[0], "Unknown")
            log(f"  -> 0x2A4E ProtocolMode set to {data[0]} ({meaning})")

    tokens.append((ctrl_pt_char, ctrl_pt_char.remove_write_requested,
                   attach_write_handler(loop, ctrl_pt_char, "0x2A4C ControlPoint", _on_ctrl_pt)))
    tokens.append((proto_mode_char, proto_mode_char.remove_write_requested,
                   attach_write_handler(loop, proto_mode_char, "0x2A4E ProtocolMode", _on_proto_mode)))

    def _on_report_sub(sender, args):
        nonlocal subscriber_count
        clients = list(sender.subscribed_clients)
        subscriber_count = len(clients)
        details = [f"max_notif={c.max_notification_size} {fmt_session(c.session)}" for c in clients]
        log(f"SUB   0x2A4D InputReport: SubscribedClientsChanged -> count={subscriber_count} {details}")
        if subscriber_count > 0:
            loop.call_soon_threadsafe(subscribed_event.set)
        else:
            loop.call_soon_threadsafe(subscribed_event.clear)

    tokens.append((report_char, report_char.remove_subscribed_clients_changed,
                   report_char.add_subscribed_clients_changed(_on_report_sub)))

    # Advertisement status change loggers
    def _make_adv_cb(svc_name: str):
        def _cb(sender, args):
            log(f"ADV   {svc_name}: status={args.status.name} error={args.error.name}")
        return _cb

    hid_adv_tok = hid_provider.add_advertisement_status_changed(_make_adv_cb("0x1812 HID"))
    bat_adv_tok = (
        bat_provider.add_advertisement_status_changed(_make_adv_cb("0x180F Battery"))
        if bat_provider is not None else None
    )

    adv_params = GattServiceProviderAdvertisingParameters()
    adv_params.is_discoverable = True
    adv_params.is_connectable = True
    assert adv_params.is_discoverable is True, "is_discoverable failed to set True"
    assert adv_params.is_connectable is True, "is_connectable failed to set True"
    log(
        f"Advertising parameters verified: "
        f"is_discoverable={adv_params.is_discoverable}, is_connectable={adv_params.is_connectable}"
    )

    try:
        if bat_provider is not None:
            bat_provider.start_advertising(adv_params)
        hid_provider.start_advertising(adv_params)
        await asyncio.sleep(1.0)
        log(f"Initial 0x1812 AdvertisementStatus: {hid_provider.advertisement_status.name}")
        if bat_provider is not None:
            log(f"Initial 0x180F AdvertisementStatus: {bat_provider.advertisement_status.name}")

        log("")
        log(">>> READY! On your iPhone:")
        log(">>>   1. Turn ON Settings -> Accessibility -> Touch -> AssistiveTouch")
        log(f">>>   2. Open Settings -> Bluetooth and look for '{win_name}'")
        log(">>>   3. Pair / Connect. Waiting up to "
            f"{duration_sec}s for 0x2A4D subscription...")
        log("")

        deadline = loop.time() + duration_sec
        step = 0
        dt = 1.0 / hz
        sending_announced = False

        while loop.time() < deadline:
            if not subscribed_event.is_set():
                sending_announced = False
                remaining = max(0.1, min(1.0, deadline - loop.time()))
                try:
                    await asyncio.wait_for(subscribed_event.wait(), timeout=remaining)
                except asyncio.TimeoutError:
                    continue

            if not sending_announced:
                log("iOS SUBSCRIBED to 0x2A4D! Starting circular mouse delta notifications...")
                sending_announced = True

            angle = (step * 2.0 * math.pi) / (hz * 2.0)  # 1 circle every 2 seconds
            dx = max(-127, min(127, int(round(radius * math.cos(angle)))))
            dy = max(-127, min(127, int(round(radius * math.sin(angle)))))
            payload = struct.pack("Bbbb", 0x00, dx, dy, 0x00)
            last_report[:] = payload

            try:
                res = await report_char.notify_value_async(to_ibuffer(payload))
                if step % int(hz) == 0:
                    statuses = [r.status.name for r in res]
                    log(f"NOTIFY 0x2A4D step={step} dx={dx:+d} dy={dy:+d} statuses={statuses}")
            except Exception as exc:
                log(f"NOTIFY 0x2A4D ERROR: {type(exc).__name__}: {exc}")

            step += 1
            await asyncio.sleep(dt)

        log("Test window finished.")
    finally:
        log("Stopping advertising and cleaning up...")
        try:
            hid_provider.stop_advertising()
        except Exception:
            pass
        if bat_provider is not None:
            try:
                bat_provider.stop_advertising()
            except Exception:
                pass
            try:
                bat_provider.remove_advertisement_status_changed(bat_adv_tok)
            except Exception:
                pass
        try:
            hid_provider.remove_advertisement_status_changed(hid_adv_tok)
        except Exception:
            pass
        for obj, rem, tok in tokens:
            try:
                rem(tok)
            except Exception:
                pass

    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Live WinRT 0x1812 HOGP mouse test for iOS")
    parser.add_argument("--duration", type=int, default=180, help="Run duration in seconds (default: 180)")
    parser.add_argument("--protection", choices=("encrypted", "plain"), default="encrypted",
                        help="GATT protection level (default: encrypted)")
    parser.add_argument("--radius", type=float, default=10.0, help="Mouse delta magnitude per step (default: 10)")
    parser.add_argument("--hz", type=float, default=25.0, help="Notification rate in Hz (default: 25)")
    args = parser.parse_args()
    try:
        return asyncio.run(run(args.duration, args.protection, args.radius, args.hz))
    except KeyboardInterrupt:
        log("Interrupted by user.")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
