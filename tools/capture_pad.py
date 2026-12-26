"""Reads the USB descriptors and the input reports of a pad connected to this PC.  Sends nothing to the pad except the
standard GET_DESCRIPTOR requests.

usage: capture_pad.py VID PID SECONDS FILE     (hex ids; FILE gets the descriptors and all different reports as JSON)
"""
import ctypes as C
import json
import struct
import sys
import time

K, CM = C.WinDLL("kernel32", use_last_error=True), C.WinDLL("cfgmgr32")
K.CreateFileW.restype = C.c_void_p
K.CreateFileW.argtypes = [C.c_wchar_p, C.c_uint32, C.c_uint32, C.c_void_p, C.c_uint32, C.c_uint32, C.c_void_p]
K.DeviceIoControl.argtypes = [C.c_void_p, C.c_uint32, C.c_void_p, C.c_uint32, C.c_void_p, C.c_uint32, C.c_void_p, C.c_void_p]
K.ReadFile.argtypes = [C.c_void_p, C.c_void_p, C.c_uint32, C.c_void_p, C.c_void_p]
K.CloseHandle.argtypes = [C.c_void_p]
BAD = C.c_void_p(-1).value
HUB, HID = "f18a0e88-c30c-11d0-8815-00a0c906bed8", "4d1e55b2-f16f-11cf-88cb-001111000030"


def interfaces(guid):
    import uuid
    g, n = (C.c_byte * 16).from_buffer_copy(uuid.UUID(guid).bytes_le), C.c_uint32()
    CM.CM_Get_Device_Interface_List_SizeW(C.byref(n), g, None, 0)
    buf = C.create_unicode_buffer(n.value)
    CM.CM_Get_Device_Interface_ListW(g, None, buf, n, 0)
    return [p for p in buf[:].split("\0") if p]


def ioctl(handle, code, data):
    buf, n = C.create_string_buffer(data, len(data)), C.c_uint32()
    return buf.raw[:n.value] if K.DeviceIoControl(handle, code, buf, len(data), buf, len(data), C.byref(n), None) else None


def descriptors(vid, pid):
    for path in interfaces(HUB):
        hub = K.CreateFileW(path, 0x40000000, 3, None, 3, 0, None)
        if hub == BAD:
            continue
        try:
            for port in range(1, 33):
                info = ioctl(hub, 0x220448, struct.pack("<I", port) + bytes(600))
                if not info or struct.unpack_from("<HH", info, 12) != (vid, pid):
                    continue
                def get(kind, length):
                    r = ioctl(hub, 0x220410, struct.pack("<IBBHHH", port, 0x80, 6, kind << 8, 0, length) + bytes(length))
                    return r[12:] if r else b""
                return info[4:22], get(2, struct.unpack_from("<H", get(2, 9), 2)[0])
        finally:
            K.CloseHandle(hub)
    raise SystemExit("device not found on a hub")


def main():
    vid, pid, seconds = int(sys.argv[1], 16), int(sys.argv[2], 16), float(sys.argv[3])
    device, config = descriptors(vid, pid)
    path = next(p for p in interfaces(HID) if f"vid_{vid:04x}&pid_{pid:04x}" in p.lower())
    handle = K.CreateFileW(path, 0x80000000, 3, None, 3, 0, None)
    if handle == BAD:
        raise C.WinError(C.get_last_error())
    reports, start, buf, n = [], time.monotonic(), C.create_string_buffer(256), C.c_uint32()
    while (now := time.monotonic() - start) < seconds:
        if not K.ReadFile(handle, buf, 256, C.byref(n), None):
            raise C.WinError(C.get_last_error())
        reports.append((round(now, 4), buf.raw[:n.value].hex()))
    K.CloseHandle(handle)
    json.dump({"device": device.hex(), "config": config.hex(), "reports": reports}, open(sys.argv[4], "w"))
    print("device", device.hex(), "\nconfig", len(config), "bytes")
    i = 0
    while i < len(config) and config[i]:
        print("  ", config[i:i + config[i]].hex(" "))
        i += config[i]
    raw = [bytes.fromhex(r) for _, r in reports]
    print(len(raw), "reports of", len(raw[0]), "bytes in", seconds, "s; first:", raw[0].hex(" "))
    print("changing bytes:", {k: f"{min(r[k] for r in raw)}..{max(r[k] for r in raw)}" for k in range(len(raw[0])) if len({r[k] for r in raw}) > 1})


if __name__ == "__main__":
    main()
