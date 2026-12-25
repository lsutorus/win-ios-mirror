"""Standalone Windows Bluetooth HID feasibility probe.

Tests Rung 1 (WinRT GattServiceProvider 0x1812 HOGP + StartAdvertising)
and Rung 2 (Winsock AF_BTH BTHPROTO_L2CAP bind/listen + WSASetService SDP),
plus control checks and read-only Rung 3 (WSL2 / usbipd-win) readiness.

Run inside the project-local uv venv:
    .venv\\Scripts\\python.exe tools\\hid-probe\\hid_probe.py
"""

from __future__ import annotations

import asyncio
import ctypes
from ctypes import wintypes
import shutil
import subprocess
import sys
import uuid


# Standard Bluetooth SIG Base UUIDs
UUID_HID = uuid.UUID("00001812-0000-1000-8000-00805f9b34fb")
UUID_DEVICE_INFO = uuid.UUID("0000180a-0000-1000-8000-00805f9b34fb")
UUID_BATTERY = uuid.UUID("0000180f-0000-1000-8000-00805f9b34fb")
UUID_HID_REPORT_MAP = uuid.UUID("00002a4b-0000-1000-8000-00805f9b34fb")
UUID_HID_REPORT = uuid.UUID("00002a4d-0000-1000-8000-00805f9b34fb")
UUID_CUSTOM_CTRL = uuid.UUID("8f5f3c10-4b22-4c9e-a731-5b1e9d0c1001")
UUID_CUSTOM_CHAR = uuid.UUID("8f5f3c10-4b22-4c9e-a731-5b1e9d0c1002")

# Minimal valid HID mouse Report Map (3 buttons, X/Y relative, wheel)
MINIMAL_MOUSE_REPORT_MAP = bytes([
    0x05, 0x01,  # Usage Page (Generic Desktop)
    0x09, 0x02,  # Usage (Mouse)
    0xA1, 0x01,  # Collection (Application)
    0x09, 0x01,  #   Usage (Pointer)
    0xA1, 0x00,  #   Collection (Physical)
    0x05, 0x09,  #     Usage Page (Button)
    0x19, 0x01,  #     Usage Minimum (1)
    0x29, 0x03,  #     Usage Maximum (3)
    0x15, 0x00,  #     Logical Minimum (0)
    0x25, 0x01,  #     Logical Maximum (1)
    0x95, 0x03,  #     Report Count (3)
    0x75, 0x01,  #     Report Size (1)
    0x81, 0x02,  #     Input (Data,Var,Abs)
    0x95, 0x01,  #     Report Count (1)
    0x75, 0x05,  #     Report Size (5)
    0x81, 0x03,  #     Input (Const,Var,Abs)
    0x05, 0x01,  #     Usage Page (Generic Desktop)
    0x09, 0x30,  #     Usage (X)
    0x09, 0x31,  #     Usage (Y)
    0x09, 0x38,  #     Usage (Wheel)
    0x15, 0x81,  #     Logical Minimum (-127)
    0x25, 0x7F,  #     Logical Maximum (127)
    0x75, 0x08,  #     Report Size (8)
    0x95, 0x03,  #     Report Count (3)
    0x81, 0x06,  #     Input (Data,Var,Rel)
    0xC0,        #   End Collection
    0xC0,        # End Collection
])


# ---------------------------------------------------------------------------
# Rung 1: WinRT BLE GATT (0x1812 + StartAdvertising)
# ---------------------------------------------------------------------------

async def _probe_gatt_service(
    label: str,
    service_uuid: uuid.UUID,
    char_uuid: uuid.UUID | None,
    char_value: bytes | None,
    notify: bool,
) -> bool:
    from winrt.windows.devices.bluetooth.genericattributeprofile import (
        GattCharacteristicProperties,
        GattLocalCharacteristicParameters,
        GattProtectionLevel,
        GattServiceProvider,
        GattServiceProviderAdvertisingParameters,
    )
    from winrt.windows.storage.streams import DataWriter

    print(f"\n  [{label}] UUID={service_uuid}")
    try:
        result = await GattServiceProvider.create_async(service_uuid)
    except Exception as exc:
        print(f"    CreateAsync EXCEPTION: {type(exc).__name__}: {exc}")
        return False

    print(f"    CreateAsync Error: {result.error.name} ({result.error.value})")
    provider = result.service_provider
    if provider is None:
        return False

    if char_uuid is not None:
        params = GattLocalCharacteristicParameters()
        props = GattCharacteristicProperties.READ
        if notify:
            props |= GattCharacteristicProperties.NOTIFY
        params.characteristic_properties = props
        params.read_protection_level = GattProtectionLevel.PLAIN
        if char_value is not None:
            writer = DataWriter()
            writer.write_bytes(char_value)
            params.static_value = writer.detach_buffer()
        try:
            char_res = await provider.service.create_characteristic_async(char_uuid, params)
            print(f"    CreateCharacteristic Error: {char_res.error.name} ({char_res.error.value})")
        except Exception as exc:
            print(f"    CreateCharacteristic EXCEPTION: {type(exc).__name__}: {exc}")

    events: list[str] = []

    def on_status_changed(sender, args):
        status_name = args.status.name
        err_name = args.error.name
        events.append(f"{status_name} (error={err_name})")
        print(f"    [event] AdvertisementStatusChanged -> {status_name}, error={err_name}")

    token = provider.add_advertisement_status_changed(on_status_changed)

    adv_params = GattServiceProviderAdvertisingParameters()
    adv_params.is_discoverable = True
    adv_params.is_connectable = True

    started_ok = False
    try:
        print("    Calling StartAdvertising(is_discoverable=True, is_connectable=True)...")
        provider.start_advertising(adv_params)
        await asyncio.sleep(1.5)
        status = provider.advertisement_status
        print(f"    AdvertisementStatus after 1.5s: {status.name} ({status.value})")
        started_ok = status.name == "STARTED"
    except Exception as exc:
        print(f"    StartAdvertising EXCEPTION: {type(exc).__name__}: {exc}")
    finally:
        try:
            provider.stop_advertising()
        except Exception as exc:
            print(f"    StopAdvertising warning: {exc}")
        try:
            provider.remove_advertisement_status_changed(token)
        except Exception:
            pass

    return started_ok


async def probe_rung1_winrt() -> dict[str, bool]:
    print("=" * 72)
    print("RUNG 1: WinRT GattServiceProvider (BLE HID-over-GATT / 0x1812)")
    print("=" * 72)

    from winrt.windows.devices.bluetooth import BluetoothAdapter
    from winrt.windows.devices.radios import Radio

    radios = await Radio.get_radios_async()
    for r in radios:
        if r.kind.name == "BLUETOOTH":
            print(f"  Bluetooth Radio: '{r.name}' -> State={r.state.name}")

    adapter = await BluetoothAdapter.get_default_async()
    if adapter is None:
        print("  Default BluetoothAdapter: NONE")
        return {"adapter": False}

    print(f"  BluetoothAddress: {adapter.bluetooth_address:012X}")
    print(f"  IsClassicSupported: {adapter.is_classic_supported}")
    print(f"  IsLowEnergySupported: {adapter.is_low_energy_supported}")
    print(f"  IsPeripheralRoleSupported: {adapter.is_peripheral_role_supported}")
    print(f"  IsCentralRoleSupported: {adapter.is_central_role_supported}")
    print(f"  IsAdvertisementOffloadSupported: {adapter.is_advertisement_offload_supported}")
    print(f"  IsExtendedAdvertisingSupported: {adapter.is_extended_advertising_supported}")
    print(f"  AreLowEnergySecureConnectionsSupported: {adapter.are_low_energy_secure_connections_supported}")

    results: dict[str, bool] = {}
    results["control_custom"] = await _probe_gatt_service(
        "CONTROL: Custom 128-bit UUID", UUID_CUSTOM_CTRL, UUID_CUSTOM_CHAR, b"\x00", notify=True
    )
    results["hid_0x1812_bare"] = await _probe_gatt_service(
        "TEST: 0x1812 HID (no chars)", UUID_HID, None, None, notify=False
    )
    results["hid_0x1812_with_map"] = await _probe_gatt_service(
        "TEST: 0x1812 HID (+ReportMap 0x2A4B)", UUID_HID, UUID_HID_REPORT_MAP, MINIMAL_MOUSE_REPORT_MAP, notify=False
    )
    results["dev_info_0x180A"] = await _probe_gatt_service(
        "TEST: 0x180A Device Information", UUID_DEVICE_INFO, None, None, notify=False
    )
    results["battery_0x180F"] = await _probe_gatt_service(
        "TEST: 0x180F Battery Service", UUID_BATTERY, None, None, notify=False
    )
    return results


# ---------------------------------------------------------------------------
# Rung 2: Winsock AF_BTH Classic HID (BTHPROTO_L2CAP + WSASetService SDP)
# ---------------------------------------------------------------------------

AF_BTH = 32
SOCK_STREAM = 1
SOCK_DGRAM = 2
SOCK_SEQPACKET = 5
BTHPROTO_RFCOMM = 0x0003
BTHPROTO_L2CAP = 0x0100
BT_PORT_ANY = 0xFFFFFFFF
SOCKET_ERROR = -1
INVALID_SOCKET = ctypes.c_uint64(-1).value if ctypes.sizeof(ctypes.c_void_p) == 8 else ctypes.c_uint32(-1).value
NS_BTH = 16
RNRSERVICE_REGISTER = 0
RNRSERVICE_DELETE = 2

WSA_ERROR_NAMES = {
    10013: "WSAEACCES",
    10022: "WSAEINVAL",
    10041: "WSAEPROTOTYPE",
    10042: "WSAENOPROTOOPT",
    10043: "WSAEPROTONOSUPPORT",
    10044: "WSAESOCKTNOSUPPORT",
    10045: "WSAEOPNOTSUPP",
    10047: "WSAEAFNOSUPPORT",
    10048: "WSAEADDRINUSE",
    10049: "WSAEADDRNOTAVAIL",
    10050: "WSAENETDOWN",
    10051: "WSAENETUNREACH",
    10093: "WSANOTINITIALISED",
    10108: "WSASERVICE_NOT_FOUND",
}


def _fmt_wsa(err: int) -> str:
    name = WSA_ERROR_NAMES.get(err, "UNKNOWN")
    return f"{err} ({name})"


class WSADATA(ctypes.Structure):
    _fields_ = [
        ("wVersion", wintypes.WORD),
        ("wHighVersion", wintypes.WORD),
        ("iMaxSockets", wintypes.USHORT),
        ("iMaxUdpDg", wintypes.USHORT),
        ("lpVendorInfo", ctypes.c_char_p),
        ("szDescription", ctypes.c_char * 257),
        ("szSystemStatus", ctypes.c_char * 129),
    ]


class GUID(ctypes.Structure):
    _fields_ = [
        ("Data1", wintypes.DWORD),
        ("Data2", wintypes.WORD),
        ("Data3", wintypes.WORD),
        ("Data4", ctypes.c_ubyte * 8),
    ]

    @staticmethod
    def from_uuid(u: uuid.UUID) -> "GUID":
        b = u.bytes_le
        g = GUID()
        g.Data1 = int.from_bytes(b[0:4], "little")
        g.Data2 = int.from_bytes(b[4:6], "little")
        g.Data3 = int.from_bytes(b[6:8], "little")
        g.Data4 = (ctypes.c_ubyte * 8)(*b[8:16])
        return g


class SOCKADDR_BTH(ctypes.Structure):
    _pack_ = 1
    _fields_ = [
        ("addressFamily", wintypes.USHORT),
        ("btAddr", ctypes.c_uint64),
        ("serviceClassId", GUID),
        ("port", wintypes.ULONG),
    ]


class SOCKET_ADDRESS(ctypes.Structure):
    _fields_ = [
        ("lpSockaddr", ctypes.c_void_p),
        ("iSockaddrLength", ctypes.c_int),
    ]


class CSADDR_INFO(ctypes.Structure):
    _fields_ = [
        ("LocalAddr", SOCKET_ADDRESS),
        ("RemoteAddr", SOCKET_ADDRESS),
        ("iSocketType", ctypes.c_int),
        ("iProtocol", ctypes.c_int),
    ]


class WSAQUERYSETW(ctypes.Structure):
    _fields_ = [
        ("dwSize", wintypes.DWORD),
        ("lpszServiceInstanceName", wintypes.LPWSTR),
        ("lpServiceClassId", ctypes.POINTER(GUID)),
        ("lpVersion", ctypes.c_void_p),
        ("lpszComment", wintypes.LPWSTR),
        ("dwNameSpace", wintypes.DWORD),
        ("lpNSProviderId", ctypes.POINTER(GUID)),
        ("lpszContext", wintypes.LPWSTR),
        ("dwNumberOfProtocols", wintypes.DWORD),
        ("lpafpProtocols", ctypes.c_void_p),
        ("lpszQueryString", wintypes.LPWSTR),
        ("dwNumberOfCsAddrs", wintypes.DWORD),
        ("lpcsaBuffer", ctypes.POINTER(CSADDR_INFO)),
        ("dwOutputFlags", wintypes.DWORD),
        ("lpBlob", ctypes.c_void_p),
    ]


def probe_rung2_winsock() -> dict[str, bool]:
    print("\n" + "=" * 72)
    print("RUNG 2: Winsock AF_BTH Classic HID (BTHPROTO_L2CAP + WSASetService SDP)")
    print("=" * 72)
    print(f"  sizeof(SOCKADDR_BTH) = {ctypes.sizeof(SOCKADDR_BTH)} bytes (expected 30)")

    ws2 = ctypes.WinDLL("ws2_32.dll")
    ws2.WSAStartup.argtypes = [wintypes.WORD, ctypes.POINTER(WSADATA)]
    ws2.WSAStartup.restype = ctypes.c_int
    ws2.WSACleanup.restype = ctypes.c_int
    ws2.WSAGetLastError.restype = ctypes.c_int
    ws2.socket.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int]
    ws2.socket.restype = ctypes.c_size_t
    ws2.bind.argtypes = [ctypes.c_size_t, ctypes.c_void_p, ctypes.c_int]
    ws2.bind.restype = ctypes.c_int
    ws2.listen.argtypes = [ctypes.c_size_t, ctypes.c_int]
    ws2.listen.restype = ctypes.c_int
    ws2.getsockname.argtypes = [ctypes.c_size_t, ctypes.c_void_p, ctypes.POINTER(ctypes.c_int)]
    ws2.getsockname.restype = ctypes.c_int
    ws2.closesocket.argtypes = [ctypes.c_size_t]
    ws2.closesocket.restype = ctypes.c_int
    ws2.WSASetServiceW.argtypes = [ctypes.POINTER(WSAQUERYSETW), ctypes.c_int, wintypes.DWORD]
    ws2.WSASetServiceW.restype = ctypes.c_int

    wsa = WSADATA()
    rc = ws2.WSAStartup(0x0202, ctypes.byref(wsa))
    if rc != 0:
        print(f"  WSAStartup failed: {_fmt_wsa(rc)}")
        return {"wsa": False}

    results: dict[str, bool] = {}

    def try_socket(label: str, sock_type: int, proto: int, port: int, test_sdp: bool = False) -> bool:
        print(f"\n  [{label}]")
        sock = ws2.socket(AF_BTH, sock_type, proto)
        if sock == INVALID_SOCKET:
            err = ws2.WSAGetLastError()
            print(f"    socket() FAILED: {_fmt_wsa(err)}")
            return False
        print(f"    socket() OK (handle={sock})")

        ok = False
        try:
            addr = SOCKADDR_BTH()
            addr.addressFamily = AF_BTH
            addr.btAddr = 0
            addr.port = port
            if ws2.bind(sock, ctypes.byref(addr), ctypes.sizeof(addr)) == SOCKET_ERROR:
                err = ws2.WSAGetLastError()
                print(f"    bind(port={port}) FAILED: {_fmt_wsa(err)}")
                return False
            print(f"    bind(port={port}) OK")

            actual = SOCKADDR_BTH()
            alen = ctypes.c_int(ctypes.sizeof(actual))
            if ws2.getsockname(sock, ctypes.byref(actual), ctypes.byref(alen)) == 0:
                print(f"    getsockname() -> btAddr={actual.btAddr:012X}, port={actual.port}")

            if ws2.listen(sock, 1) == SOCKET_ERROR:
                err = ws2.WSAGetLastError()
                print(f"    listen() FAILED: {_fmt_wsa(err)}")
                return False
            print("    listen() OK")
            ok = True

            if test_sdp:
                hid_svc_guid = GUID.from_uuid(uuid.UUID("00001124-0000-1000-8000-00805f9b34fb"))
                csaddr = CSADDR_INFO()
                csaddr.LocalAddr.lpSockaddr = ctypes.addressof(actual)
                csaddr.LocalAddr.iSockaddrLength = ctypes.sizeof(actual)
                csaddr.RemoteAddr.lpSockaddr = ctypes.addressof(actual)
                csaddr.RemoteAddr.iSockaddrLength = ctypes.sizeof(actual)
                csaddr.iSocketType = sock_type
                csaddr.iProtocol = proto

                qs = WSAQUERYSETW()
                qs.dwSize = ctypes.sizeof(WSAQUERYSETW)
                qs.lpszServiceInstanceName = "win-ios-mirror HID Probe"
                qs.lpServiceClassId = ctypes.pointer(hid_svc_guid)
                qs.lpszComment = "Feasibility probe"
                qs.dwNameSpace = NS_BTH
                qs.dwNumberOfCsAddrs = 1
                qs.lpcsaBuffer = ctypes.pointer(csaddr)

                sdp_rc = ws2.WSASetServiceW(ctypes.byref(qs), RNRSERVICE_REGISTER, 0)
                if sdp_rc == SOCKET_ERROR:
                    err = ws2.WSAGetLastError()
                    print(f"    WSASetServiceW(REGISTER, HID 0x1124) FAILED: {_fmt_wsa(err)}")
                    ok = False
                else:
                    print("    WSASetServiceW(REGISTER, HID 0x1124) OK")
                    ws2.WSASetServiceW(ctypes.byref(qs), RNRSERVICE_DELETE, 0)
        finally:
            ws2.closesocket(sock)
        return ok

    try:
        results["control_rfcomm"] = try_socket(
            "CONTROL: AF_BTH / SOCK_STREAM / BTHPROTO_RFCOMM (BT_PORT_ANY)",
            SOCK_STREAM, BTHPROTO_RFCOMM, BT_PORT_ANY,
        )
        results["l2cap_stream_psm17"] = try_socket(
            "TEST: AF_BTH / SOCK_STREAM / BTHPROTO_L2CAP (PSM 17 HID Control)",
            SOCK_STREAM, BTHPROTO_L2CAP, 17, test_sdp=True,
        )
        results["l2cap_stream_psm19"] = try_socket(
            "TEST: AF_BTH / SOCK_STREAM / BTHPROTO_L2CAP (PSM 19 HID Interrupt)",
            SOCK_STREAM, BTHPROTO_L2CAP, 19, test_sdp=True,
        )
        results["l2cap_seqpacket_psm17"] = try_socket(
            "TEST: AF_BTH / SOCK_SEQPACKET / BTHPROTO_L2CAP (PSM 17)",
            SOCK_SEQPACKET, BTHPROTO_L2CAP, 17, test_sdp=True,
        )
        results["l2cap_dgram_psm17"] = try_socket(
            "TEST: AF_BTH / SOCK_DGRAM / BTHPROTO_L2CAP (PSM 17)",
            SOCK_DGRAM, BTHPROTO_L2CAP, 17, test_sdp=True,
        )
    finally:
        ws2.WSACleanup()

    return results


# ---------------------------------------------------------------------------
# Rung 3 readiness check (read-only)
# ---------------------------------------------------------------------------

def probe_rung3_readiness() -> None:
    print("\n" + "=" * 72)
    print("RUNG 3 READINESS: WSL2 + usbipd-win (for Google Bumble over libusb)")
    print("=" * 72)

    usbipd = shutil.which("usbipd")
    print(f"  usbipd-win: {usbipd if usbipd else 'NOT INSTALLED'}")

    try:
        proc = subprocess.run(
            ["wsl", "--list", "--verbose"],
            capture_output=True, text=True, timeout=10,
        )
        out = (proc.stdout + proc.stderr).replace("\x00", "").strip()
        print("  WSL distros:")
        for line in out.splitlines():
            if line.strip():
                print(f"    {line.strip()}")
    except Exception as exc:
        print(f"  WSL check error: {exc}")


async def main() -> int:
    print(f"Python: {sys.version}")
    r1 = await probe_rung1_winrt()
    r2 = probe_rung2_winsock()
    probe_rung3_readiness()

    print("\n" + "=" * 72)
    print("SUMMARY")
    print("=" * 72)
    rung1_viable = r1.get("hid_0x1812_with_map", False) or r1.get("hid_0x1812_bare", False)
    rung2_viable = any(
        r2.get(k, False)
        for k in ("l2cap_stream_psm17", "l2cap_stream_psm19", "l2cap_seqpacket_psm17", "l2cap_dgram_psm17")
    )
    print(f"  Rung 1 (WinRT 0x1812 HOGP StartAdvertising): {'VIABLE' if rung1_viable else 'BLOCKED'}")
    print(f"    - Custom UUID control advertising:         {'PASS' if r1.get('control_custom') else 'FAIL'}")
    print(f"  Rung 2 (Winsock AF_BTH L2CAP + SDP):         {'VIABLE' if rung2_viable else 'BLOCKED'}")
    print(f"    - RFCOMM control socket:                   {'PASS' if r2.get('control_rfcomm') else 'FAIL'}")
    if not rung1_viable and not rung2_viable:
        print("  -> Recommendation: Proceed to Rung 3 (Google Bumble over libusb in WSL2 via usbipd-win).")
    return 0


if __name__ == "__main__":
    raise SystemExit(asyncio.run(main()))
