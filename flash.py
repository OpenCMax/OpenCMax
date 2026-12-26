"""Installs OpenCMax, or the original firmware v1.24, on a CronusMAX PLUS connected by its PC PROG port (Windows)."""

import argparse
from contextlib import contextmanager
import ctypes as c
from ctypes import wintypes as w
from dataclasses import dataclass
import hashlib
from pathlib import Path
import sys
import time
import uuid


PACKAGE_NAME = "firmware/OpenCMax_1.50.fw2"     # the published version; one built from the sources is in build/
REPORT_LENGTH = 258
REPORT_INTERVAL_SECONDS = 0.010
ENTER_PROGRAMMING = bytes.fromhex("ff 00 00 01") + bytes(60)
TERMINATE_PROGRAMMING = b"\xff\xff" + bytes(256)
VERSION_QUERY = bytes.fromhex("f0 00 00 01") + bytes(60)
VERSION_REPLY_HEADER = bytes.fromhex("f0 04 00 01")

NORMAL = ("VID_2008&PID_0001", (0x0200, 0xFFAB, 65, 65))
BOOTLOADER = ("VID_2508&PID_8001", (0x001C, 0xFF9C, 0, 259))
INVALID_HANDLE = c.c_void_p(-1).value
CR_BUFFER_SMALL = 0x1A
CR_NO_SUCH_DEVNODE = 0x0D
IO_PENDING = 997
WAIT_TIMEOUT = 258


class DevicePropertyKey(c.Structure):
    _fields_ = [("guid", c.c_ubyte * 16), ("pid", w.DWORD)]


class Overlapped(c.Structure):
    _fields_ = [
        ("internal", c.c_size_t),
        ("internal_high", c.c_size_t),
        ("offset", w.DWORD),
        ("offset_high", w.DWORD),
        ("event", w.HANDLE),
    ]


@dataclass(frozen=True)
class Interface:
    path: str
    locations: frozenset


@dataclass(frozen=True)
class Firmware:
    version: str
    version_bytes: bytes
    data_reports: int


SUPPORTED_PACKAGES = {
    "e803f631666485975dfaff0bc696cd1d8bbe0c727c4727d37b21d9e14e8625c1": Firmware("1.24", b"\x24\x00", 278),
    "e5e12065b9b4a5652b94b5b8c28cb1654eb203eaeb09bc4ad0cbb5ac55272ec4": Firmware("1.50", b"\x50\x00", 289),
}
SCRIPT_SLOTS = 0x15F00               # an own build must end below: scripts, identity table and boot loader follow
LEFT_ALONE = range(0x116, 0x11C)     # pages with a copy of boot loader code


def api(dll, name, result, *arguments):
    function = getattr(dll, name)
    function.restype = result
    function.argtypes = arguments
    return function


def check_cm(result, operation):
    if result:
        raise OSError(f"{operation}: Configuration Manager status {result:#x}")


class WindowsHid:
    def __init__(self):
        kernel = c.WinDLL("kernel32", use_last_error=True)
        hid = c.WinDLL("hid", use_last_error=True)
        cm = c.WinDLL("cfgmgr32")
        pointer = c.c_void_p
        dword_pointer = c.POINTER(w.DWORD)
        overlapped_pointer = c.POINTER(Overlapped)

        self.create_file = api(kernel, "CreateFileW", w.HANDLE, w.LPCWSTR, w.DWORD,
                               w.DWORD, pointer, w.DWORD, w.DWORD, w.HANDLE)
        self.close_handle = api(kernel, "CloseHandle", w.BOOL, w.HANDLE)
        self.create_event = api(kernel, "CreateEventW", w.HANDLE, pointer, w.BOOL,
                                w.BOOL, w.LPCWSTR)
        self.read_file = api(kernel, "ReadFile", w.BOOL, w.HANDLE, pointer,
                             w.DWORD, dword_pointer, overlapped_pointer)
        self.write_file = api(kernel, "WriteFile", w.BOOL, w.HANDLE, pointer,
                              w.DWORD, dword_pointer, overlapped_pointer)
        self.get_result = api(kernel, "GetOverlappedResult", w.BOOL, w.HANDLE,
                              overlapped_pointer, dword_pointer, w.BOOL)
        self.get_result_ex = api(kernel, "GetOverlappedResultEx", w.BOOL, w.HANDLE,
                                 overlapped_pointer, dword_pointer, w.DWORD, w.BOOL)
        self.cancel = api(kernel, "CancelIoEx", w.BOOL, w.HANDLE, overlapped_pointer)
        self.get_preparsed = api(hid, "HidD_GetPreparsedData", c.c_ubyte, w.HANDLE,
                                 c.POINTER(pointer))
        self.free_preparsed = api(hid, "HidD_FreePreparsedData", c.c_ubyte, pointer)
        self.get_caps = api(hid, "HidP_GetCaps", w.LONG, pointer, c.POINTER(w.USHORT))
        self.set_output = api(hid, "HidD_SetOutputReport", c.c_ubyte, w.HANDLE,
                              pointer, w.DWORD)

        self.id_list_size = api(cm, "CM_Get_Device_ID_List_SizeW", w.DWORD,
                                dword_pointer, w.LPCWSTR, w.DWORD)
        self.id_list = api(cm, "CM_Get_Device_ID_ListW", w.DWORD, w.LPCWSTR,
                           w.LPWSTR, w.DWORD, w.DWORD)
        self.locate = api(cm, "CM_Locate_DevNodeW", w.DWORD, dword_pointer,
                          w.LPCWSTR, w.DWORD)
        self.get_child = api(cm, "CM_Get_Child", w.DWORD, dword_pointer, w.DWORD, w.DWORD)
        self.get_sibling = api(cm, "CM_Get_Sibling", w.DWORD, dword_pointer, w.DWORD, w.DWORD)
        self.get_id = api(cm, "CM_Get_Device_IDW", w.DWORD, w.DWORD, w.LPWSTR,
                          w.DWORD, w.DWORD)
        self.get_property = api(cm, "CM_Get_DevNode_PropertyW", w.DWORD, w.DWORD,
                                c.POINTER(DevicePropertyKey), dword_pointer,
                                pointer, dword_pointer, w.DWORD)
        self.interface_size = api(cm, "CM_Get_Device_Interface_List_SizeW",
                                  w.DWORD, dword_pointer, pointer, w.LPCWSTR, w.DWORD)
        self.interface_list = api(cm, "CM_Get_Device_Interface_ListW", w.DWORD,
                                  pointer, w.LPCWSTR, w.LPWSTR, w.DWORD, w.DWORD)
        self.hid_guid = (c.c_ubyte * 16)()
        api(hid, "HidD_GetHidGuid", None, pointer)(self.hid_guid)

    @contextmanager
    def open(self, path, access=0, overlapped=False):
        share_mode = 0 if access else 3
        flags = 0x40000000 if overlapped else 0
        handle = self.create_file(path, access, share_mode, None, 3, flags, None)
        if handle == INVALID_HANDLE:
            raise c.WinError(c.get_last_error())
        try:
            yield handle
        finally:
            self.close_handle(handle)

    def capabilities(self, handle):
        preparsed = c.c_void_p()
        if not self.get_preparsed(handle, c.byref(preparsed)):
            raise c.WinError(c.get_last_error())
        try:
            # HIDP_CAPS has 32 USHORT fields. The first four describe this collection.
            caps = (w.USHORT * 32)()
            status = self.get_caps(preparsed, caps)
            if status != 0x00110000:
                raise OSError(f"HidP_GetCaps status {status & 0xFFFFFFFF:#x}")
            return tuple(caps[:4])
        finally:
            self.free_preparsed(preparsed)

    def physical_locations(self, node):
        key = DevicePropertyKey(
            (c.c_ubyte * 16).from_buffer_copy(uuid.UUID("a45c254e-df1c-4efd-8020-67d146a850e0").bytes_le),
            37,  # DEVPKEY_Device_LocationPaths
        )
        size = w.DWORD()
        kind = w.DWORD()
        status = self.get_property(node, c.byref(key), c.byref(kind), None, c.byref(size), 0)
        if status != CR_BUFFER_SMALL:
            check_cm(status, "Get USB location size")
        buffer = c.create_string_buffer(size.value)
        check_cm(self.get_property(node, c.byref(key), c.byref(kind), buffer, c.byref(size), 0),
                 "Get USB location")
        if kind.value != 0x2012:
            raise OSError("USB location is not a Windows string list")
        locations = frozenset(filter(None, buffer.raw[:size.value].decode("utf-16-le").upper().split("\0")))
        if not locations:
            raise OSError("USB device has no physical location")
        return locations

    def find(self, mode, locations=None):
        hardware, capabilities = mode
        flags = 0x101  # Enumerate present USB instance IDs.
        size = w.DWORD()
        check_cm(self.id_list_size(c.byref(size), "USB", flags), "Size USB instance list")
        instances = c.create_unicode_buffer(size.value)
        check_cm(self.id_list("USB", instances, size.value, flags), "Read USB instance list")
        candidates = []
        for instance in instances[:].split("\0"):
            if not instance.upper().startswith(f"USB\\{hardware}\\"):
                continue
            physical = w.DWORD()
            status = self.locate(c.byref(physical), instance, 0)
            if status == CR_NO_SUCH_DEVNODE:
                continue
            check_cm(status, "Locate CronusMAX PLUS")
            device_locations = self.physical_locations(physical)
            if locations is not None and not locations.intersection(device_locations):
                continue

            child = w.DWORD()
            status = self.get_child(c.byref(child), physical, 0)
            while status == 0:
                instance_id = c.create_unicode_buffer(200)
                check_cm(self.get_id(child, instance_id, len(instance_id), 0), "Read HID instance ID")
                check_cm(self.interface_size(c.byref(size), self.hid_guid, instance_id.value, 0),
                         "Size HID interface list")
                interfaces = c.create_unicode_buffer(size.value)
                check_cm(self.interface_list(self.hid_guid, instance_id.value, interfaces, size.value, 0),
                         "Read HID interface list")
                for path in filter(None, interfaces[:].split("\0")):
                    with self.open(path) as handle:
                        if self.capabilities(handle) == capabilities:
                            candidates.append(Interface(path, device_locations))
                status = self.get_sibling(c.byref(child), child.value, 0)
            if status != CR_NO_SUCH_DEVNODE:
                check_cm(status, "Enumerate HID children")

        if len(candidates) > 1:
            raise OSError("Multiple matching HID interfaces. Connect only one CronusMAX PLUS.")
        return candidates[0] if candidates else None

    def wait_for(self, mode, locations, seconds=15):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            try:
                interface = self.find(mode, locations)
            except OSError as error:
                if getattr(error, "winerror", None) not in (2, 1167):
                    raise
            else:
                if interface:
                    return interface
            time.sleep(0.05)
        raise TimeoutError(f"{mode[0]} did not appear on the original USB port")

    def transfer(self, operation, handle, buffer, length, timeout_ms):
        event = self.create_event(None, True, False, None)
        if not event:
            raise c.WinError(c.get_last_error())
        overlapped = Overlapped(event=event)
        transferred = w.DWORD()
        pending = False
        try:
            if not operation(handle, buffer, length, c.byref(transferred), c.byref(overlapped)):
                error = c.get_last_error()
                if error != IO_PENDING:
                    raise c.WinError(error)
                pending = True
                if not self.get_result_ex(handle, c.byref(overlapped), c.byref(transferred), timeout_ms, False):
                    error = c.get_last_error()
                    if error == WAIT_TIMEOUT:
                        raise TimeoutError("Timed out waiting for the HID transfer")
                    raise c.WinError(error)
                pending = False
            if transferred.value != length:
                raise OSError(f"HID transferred {transferred.value} of {length} bytes")
        finally:
            if pending:
                self.cancel(handle, c.byref(overlapped))
                self.get_result(handle, c.byref(overlapped), c.byref(transferred), True)
            self.close_handle(event)

    def verify_version(self, normal, firmware):
        with self.open(normal.path, 0xC0000000, overlapped=True) as handle:
            output = b"\0" + VERSION_QUERY
            self.transfer(self.write_file, handle, output, len(output), 3000)
            deadline = time.monotonic() + 5
            while (timeout_ms := int((deadline - time.monotonic()) * 1000)) > 0:
                report = c.create_string_buffer(65)
                self.transfer(self.read_file, handle, report, len(report), timeout_ms)
                if report.raw[:5] == b"\0" + VERSION_REPLY_HEADER:
                    if report.raw[5:7] != firmware.version_bytes:
                        raise OSError(f"Expected v{firmware.version}, got firmware version bytes {report.raw[5:7].hex(' ')}")
                    return
        raise TimeoutError("No matching firmware version response after reboot")

    def install(self, package, firmware):
        normal = self.find(NORMAL)
        if not normal:
            raise OSError("No CronusMAX PLUS in normal mode. Plug in one device and close Cronus Pro.")

        print("Entering programming mode", flush=True)
        with self.open(normal.path, 0x40000000, overlapped=True) as handle:
            output = b"\0" + ENTER_PROGRAMMING
            self.transfer(self.write_file, handle, output, len(output), 3000)

        boot = self.wait_for(BOOTLOADER, normal.locations)
        print(f"Sending {firmware.data_reports} data reports followed by the terminal report", flush=True)
        with self.open(boot.path, 0x40000000) as handle:
            for index in range(firmware.data_reports + 1):
                if index:
                    time.sleep(REPORT_INTERVAL_SECONDS)
                offset = index * REPORT_LENGTH
                report = package[offset:offset + REPORT_LENGTH] if index < firmware.data_reports else TERMINATE_PROGRAMMING
                output = b"\0" + report
                if not self.set_output(handle, output, len(output)):
                    error = c.get_last_error()
                    raise OSError(f"Report {index + 1} of {firmware.data_reports + 1}: {c.WinError(error)}")

        print(f"Waiting for normal mode and verifying v{firmware.version}", flush=True)
        self.verify_version(self.wait_for(NORMAL, normal.locations), firmware)


def check_own_build(package, path):
    """A package made with tools/build.py from changed sources: exactly the file that was built, inside the firmware area."""
    checksum = path.with_name(path.name + ".sha256")
    if not checksum.is_file():
        raise ValueError(f"{checksum.name}, which tools/build.py writes next to the package, is missing")
    if checksum.read_text(encoding="ascii").split()[:1] != [hashlib.sha256(package).hexdigest()]:
        raise ValueError("The package is incomplete or changed: it does not match its .sha256 file. Build it again")
    sys.path.insert(0, str(Path(__file__).resolve().parent / "tools"))
    from decode_fw2 import decode, split
    _, pages = split(package)
    end = max(pages) + 1
    if not LEFT_ALONE.stop < end <= SCRIPT_SLOTS >> 8 or set(pages) != set(range(end)) - set(LEFT_ALONE):
        raise ValueError("The package does not cover exactly the firmware area")
    image = decode(package)[1]
    low, high = image[0xF226:0xF228]     # ldi r24, version
    if image[1] != 0x94 or low & 0xF0 != 0x80 or high & 0xF0 != 0xE0:
        raise ValueError("The package does not contain a firmware built from v1.24")
    version = (high & 15) << 4 | low & 15
    return Firmware(f"1.{version:02x}", bytes((version, 0)), len(package) // REPORT_LENGTH)


def load_package(path, own_build=False):
    package = path.read_bytes()
    digest = hashlib.sha256(package).hexdigest()
    firmware = SUPPORTED_PACKAGES.get(digest)
    if firmware is None:
        if not own_build:
            raise ValueError("Unknown package: the SHA-256 differs from the published ones. "
                             "For a package you have built yourself add --own-build")
        firmware = check_own_build(package, path)
    return package, firmware, digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path, nargs="?", default=Path(__file__).resolve().parent / PACKAGE_NAME,
                        help=f"firmware package (default: {PACKAGE_NAME})")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true", help="validate and show the plan (default)")
    mode.add_argument("--write", action="store_true", help="install on one connected device")
    parser.add_argument("--own-build", action="store_true", help="accept a package made with tools/build.py")
    args = parser.parse_args()
    try:
        package, firmware, digest = load_package(args.package, args.own_build)
        print(f"Verified v{firmware.version}: {args.package} ({len(package)} bytes, SHA-256 {digest})", flush=True)
        if not args.write:
            print("Dry run: interrupt OUT to enter programming mode; wait for 2508:8001 on the same USB port")
            print(f"Send {firmware.data_reports} x {REPORT_LENGTH} bytes via HID SET_REPORT, "
                  "then FF FF followed by 256 zero bytes")
            print("Wait 10 ms after each successful report before sending the next")
            print(f"Wait for 2008:0001 on the same port and query firmware version {firmware.version}")
            return 0
        if sys.platform != "win32":
            raise OSError("Firmware installation requires Windows")
        WindowsHid().install(package, firmware)
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    print(f"Device firmware version {firmware.version} confirmed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
