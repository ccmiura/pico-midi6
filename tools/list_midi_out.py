"""List WinMM outputs without opening ports or sending MIDI messages."""
import ctypes as c
import re
import sys


def identify(path):
    match = re.search(r'vid_cafe&pid_4066&mi_([0-9a-f]{2})(?=[#&\\]|$)', path, re.I)
    if not match:
        return "?"
    interface = int(match[1], 16)
    if interface not in range(0, 12, 2):
        return "?"
    return f"MI_{interface:02X}"


class MidiOutCaps(c.Structure):
    _fields_ = [('mid', c.c_uint16), ('pid', c.c_uint16), ('version', c.c_uint32),
                ('name', c.c_wchar * 32), ('technology', c.c_uint16),
                ('voices', c.c_uint16), ('notes', c.c_uint16),
                ('channels', c.c_uint16), ('support', c.c_uint32)]


def main():
    if sys.platform != "win32":
        sys.exit("Run with Windows Python, outside WSL.")
    winmm = c.WinDLL("winmm")
    caps = winmm.midiOutGetDevCapsW
    caps.argtypes = [c.c_size_t, c.POINTER(MidiOutCaps), c.c_uint]
    query = winmm.midiOutMessage
    query.argtypes = [c.c_void_p, c.c_uint, c.c_void_p, c.c_size_t]
    print("WinMM ID | Pico USB | Windows name")
    for index in range(winmm.midiOutGetNumDevs()):
        info = MidiOutCaps()
        name = "?" if caps(index, c.byref(info), c.sizeof(info)) else info.name
        size = c.c_uint32()
        path = ""
        # DRV_QUERYDEVICEINTERFACESIZE and DRV_QUERYDEVICEINTERFACE use byte sizes.
        if not query(index, 0x080D, c.byref(size), 0) and size.value:
            buf = c.create_unicode_buffer(size.value // 2 + 1)
            if not query(index, 0x080C, buf, size.value):
                path = buf.value
        print(f"{index:8} | {identify(path):8} | {name}")


if __name__ == "__main__":
    main()
