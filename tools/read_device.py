"""Read-only queries to a CronusMAX PLUS on its PC PROG port (Windows).

usage: read_device.py                          firmware version
       read_device.py --slots                  records of the nine script slots
       read_device.py --flash START END FILE   copy flash to a file, for example 0 0x1ef00 backup.bin
       read_device.py --info                   also the device information: contains the SERIAL NUMBER of the device,
                                               do not publish it

Only the commands 0xF0, 0xF1, 0x0D and 0xFD are ever sent. A flash copy contains your scripts.
"""
import ctypes as C
from ctypes import wintypes as W
import sys

VID, PID = 0x2008, 0x0001
# These commands only read: no flash or EEPROM write in their handlers.
ALLOWED = {0xF0, 0xF1, 0x0D, 0xFD}
IDENTITY = range(0x1EF00, 0x1F000)          # per-device identity table: never read
REPORT = 64                                 # firmware report body size


def q0d(index):
    # request layout: [0]=cmd [1..3]=00 00 01 [4]=index [5]=flag(0)
    return bytes([0x0D, 0x00, 0x00, 0x01, index & 0xFF, 0x00])


def qfd(addr, size):
    assert 0 < size <= 60 and 0 <= addr and addr + size <= 0x20000     # firmware does not check the size
    assert addr + size <= IDENTITY.start or addr >= IDENTITY.stop
    return bytes([0xFD, 5, 0, 1]) + addr.to_bytes(4, "little") + bytes([size])


QUERIES = {
    0xF0: bytes([0xF0, 0x00, 0x00, 0x01]),
    0xF1: bytes([0xF1, 0x00, 0x00, 0x01]),
}
setupapi = C.WinDLL("setupapi")
hid = C.WinDLL("hid")
kernel32 = C.WinDLL("kernel32")

GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
FILE_SHARE_RW = 0x03
OPEN_EXISTING = 3
INVALID = (1 << (8 * C.sizeof(C.c_void_p))) - 1   # INVALID_HANDLE_VALUE
DIGCF_PRESENT = 0x02
DIGCF_DEVICEINTERFACE = 0x10
H = W.HANDLE
BOOL = W.BOOL


class GUID(C.Structure):
    _fields_ = [("Data1", W.DWORD), ("Data2", W.WORD), ("Data3", W.WORD),
                ("Data4", C.c_ubyte * 8)]


class SP_DEVICE_INTERFACE_DATA(C.Structure):
    _fields_ = [("cbSize", W.DWORD), ("InterfaceClassGuid", GUID),
                ("Flags", W.DWORD), ("Reserved", C.POINTER(W.ULONG))]


class HIDD_ATTRIBUTES(C.Structure):
    _fields_ = [("Size", W.ULONG), ("VendorID", W.USHORT),
                ("ProductID", W.USHORT), ("VersionNumber", W.USHORT)]


class HIDP_CAPS(C.Structure):
    _fields_ = [("Usage", W.USHORT), ("UsagePage", W.USHORT),
                ("InputReportByteLength", W.USHORT),
                ("OutputReportByteLength", W.USHORT),
                ("FeatureReportByteLength", W.USHORT),
                ("Reserved", W.USHORT * 17),
                ("fields", W.USHORT * 10)]


# --- Win32 prototypes (critical on 64-bit: handles must not be truncated) ---
PV = C.c_void_p
kernel32.CreateFileW.restype = H
kernel32.CreateFileW.argtypes = [W.LPCWSTR, W.DWORD, W.DWORD, PV, W.DWORD, W.DWORD, H]
kernel32.CloseHandle.argtypes = [H]
kernel32.WriteFile.argtypes = [H, PV, W.DWORD, C.POINTER(W.DWORD), PV]
kernel32.ReadFile.argtypes = [H, PV, W.DWORD, C.POINTER(W.DWORD), PV]
kernel32.GetLastError.restype = W.DWORD

setupapi.SetupDiGetClassDevsW.restype = H
setupapi.SetupDiGetClassDevsW.argtypes = [PV, W.LPCWSTR, H, W.DWORD]
setupapi.SetupDiEnumDeviceInterfaces.restype = BOOL
setupapi.SetupDiEnumDeviceInterfaces.argtypes = [H, PV, PV, W.DWORD, PV]
setupapi.SetupDiGetDeviceInterfaceDetailW.restype = BOOL
setupapi.SetupDiGetDeviceInterfaceDetailW.argtypes = [H, PV, PV, W.DWORD, C.POINTER(W.DWORD), PV]
setupapi.SetupDiDestroyDeviceInfoList.argtypes = [H]

hid.HidD_GetHidGuid.argtypes = [PV]
hid.HidD_GetAttributes.restype = BOOL
hid.HidD_GetAttributes.argtypes = [H, PV]
hid.HidD_GetPreparsedData.restype = BOOL
hid.HidD_GetPreparsedData.argtypes = [H, C.POINTER(PV)]
hid.HidD_FreePreparsedData.argtypes = [PV]
hid.HidP_GetCaps.restype = C.c_long
hid.HidP_GetCaps.argtypes = [PV, PV]


def hid_guid():
    g = GUID()
    hid.HidD_GetHidGuid(C.byref(g))
    return g


def device_paths():
    g = hid_guid()
    h = setupapi.SetupDiGetClassDevsW(C.byref(g), None, None,
                                      DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)
    if h == INVALID:
        raise OSError("SetupDiGetClassDevs failed")
    try:
        idx = 0
        while True:
            did = SP_DEVICE_INTERFACE_DATA()
            did.cbSize = C.sizeof(did)
            if not setupapi.SetupDiEnumDeviceInterfaces(h, None, C.byref(g), idx,
                                                        C.byref(did)):
                break
            idx += 1
            need = W.DWORD(0)
            setupapi.SetupDiGetDeviceInterfaceDetailW(h, C.byref(did), None, 0,
                                                      C.byref(need), None)
            buf = C.create_string_buffer(need.value)
            # cbSize of SP_DEVICE_INTERFACE_DETAIL_DATA_W: 4+2 bytes path start
            C.cast(buf, C.POINTER(W.DWORD))[0] = 8 if C.sizeof(C.c_void_p) == 8 else 6
            if not setupapi.SetupDiGetDeviceInterfaceDetailW(h, C.byref(did), buf,
                                                             need, None, None):
                continue
            yield C.wstring_at(C.addressof(buf) + C.sizeof(W.DWORD))
    finally:
        setupapi.SetupDiDestroyDeviceInfoList(h)


def open_rw(path):
    h = kernel32.CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_RW,
                             None, OPEN_EXISTING, 0, None)
    return h if h != INVALID else None


def find_device():
    for path in device_paths():
        h = open_rw(path)
        if not h:
            continue
        attr = HIDD_ATTRIBUTES()
        attr.Size = C.sizeof(attr)
        if hid.HidD_GetAttributes(h, C.byref(attr)) and \
           attr.VendorID == VID and attr.ProductID == PID:
            return h, path, attr
        kernel32.CloseHandle(h)
    return None, None, None


def caps(h):
    pre = C.c_void_p()
    if not hid.HidD_GetPreparsedData(h, C.byref(pre)):
        return None
    try:
        c = HIDP_CAPS()
        if hid.HidP_GetCaps(pre, C.byref(c)) != 0x00110000:  # HIDP_STATUS_SUCCESS
            return None
        return c
    finally:
        hid.HidD_FreePreparsedData(pre)


def exchange(h, cmd, out_len, in_len, body=None):
    assert cmd in ALLOWED, "command not in read-only allow-list"
    if body is None:
        body = QUERIES[cmd]
    assert body[0] == cmd, "body/command mismatch"
    body = body.ljust(REPORT, b"\x00")
    out = bytes([0x00]) + body                      # report id 0 + 64 body
    out = out.ljust(out_len, b"\x00")
    wrote = W.DWORD(0)
    if not kernel32.WriteFile(h, out, len(out), C.byref(wrote), None):
        raise OSError("WriteFile failed err=%d" % kernel32.GetLastError())
    inbuf = C.create_string_buffer(in_len)
    read = W.DWORD(0)
    if not kernel32.ReadFile(h, inbuf, in_len, C.byref(read), None):
        raise OSError("ReadFile failed err=%d" % kernel32.GetLastError())
    data = inbuf.raw[:read.value]
    return data[1:] if data and data[0] == 0 else data   # strip report id


def main():
    h, path, attr = find_device()
    if not h:
        print("device VID_2008 PID_0001 not found / not openable")
        return 1
    try:
        print("device: %s" % path)
        print("attrs : VID=%04x PID=%04x bcdDevice=%04x" %
              (attr.VendorID, attr.ProductID, attr.VersionNumber))
        c = caps(h)
        if c:
            print("hidcaps: UsagePage=%04x Usage=%04x in=%d out=%d feat=%d" %
                  (c.UsagePage, c.Usage, c.InputReportByteLength,
                   c.OutputReportByteLength, c.FeatureReportByteLength))
            out_len = c.OutputReportByteLength or REPORT + 1
            in_len = c.InputReportByteLength or REPORT + 1
        else:
            print("hidcaps: unavailable; using 65")
            out_len = in_len = REPORT + 1
        if "--flash" in sys.argv:
            i = sys.argv.index("--flash")
            addr, end = int(sys.argv[i + 1], 0), int(sys.argv[i + 2], 0)
            data = bytearray()
            while addr < end:
                n = min(60, end - addr)
                r = exchange(h, 0xFD, out_len, in_len, qfd(addr, n))
                if r[:4] != bytes([0xFD, n, 0, 1]):
                    raise OSError("unexpected reply %s at 0x%05x" % (r[:4].hex(), addr))
                data += r[4:4 + n]
                addr += n
            with open(sys.argv[i + 3], "wb") as f:
                f.write(data)
            print("read %d bytes of flash" % len(data))
            return 0
        if "--slots" in sys.argv:
            # flag 0 = record only, exactly one reply per request (no script body)
            for i in range(1, 10):
                r = exchange(h, 0x0D, out_len, in_len, q0d(i))
                print("slot %d hdr=%s record=%s" % (i, r[:4].hex(" "), r[4:].rstrip(b"\x00").hex(" ")))
            return 0
        reply = exchange(h, 0xF0, out_len, in_len)
        print("firmware 1.%02x" % reply[4])
        if "--info" in sys.argv:
            print("info    ", exchange(h, 0xF1, out_len, in_len)[4:30].hex(" "))
    finally:
        kernel32.CloseHandle(h)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
