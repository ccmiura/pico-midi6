# Read-only WinMM enumeration. No MIDI ports are opened.
if (-not ('PicoMidiNames' -as [type])) {
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class PicoMidiNames {
    [DllImport("winmm.dll")] public static extern uint midiOutGetNumDevs();
    [DllImport("winmm.dll")] static extern uint midiOutGetDevCapsA(UIntPtr id, IntPtr data, uint size);
    [DllImport("winmm.dll")] static extern uint midiOutGetDevCapsW(UIntPtr id, IntPtr data, uint size);
    [DllImport("winmm.dll")] static extern uint midiOutMessage(UIntPtr id, uint msg, IntPtr data, UIntPtr size);

    public static string Name(uint index, bool wide) {
        IntPtr data = Marshal.AllocHGlobal(84);
        try {
            UIntPtr id = new UIntPtr(index);
            uint err = wide ? midiOutGetDevCapsW(id,data,84) : midiOutGetDevCapsA(id,data,52);
            if (err != 0) return "Error " + err;
            IntPtr name = IntPtr.Add(data,8);
            return wide ? Marshal.PtrToStringUni(name) : Marshal.PtrToStringAnsi(name);
        } finally { Marshal.FreeHGlobal(data); }
    }

    public static string Path(uint index) {
        UIntPtr id = new UIntPtr(index);
        IntPtr data = Marshal.AllocHGlobal(4);
        int bytes;
        try {
            if (midiOutMessage(id,0x80D,data,UIntPtr.Zero) != 0) return "";
            bytes = Marshal.ReadInt32(data);
        } finally { Marshal.FreeHGlobal(data); }
        if (bytes < 2 || bytes > 65536) return "";
        data = Marshal.AllocHGlobal(bytes);
        try {
            if (midiOutMessage(id,0x80C,data,new UIntPtr((uint)bytes)) != 0) return "";
            return Marshal.PtrToStringUni(data,bytes/2).TrimEnd('\0');
        } finally { Marshal.FreeHGlobal(data); }
    }
}
'@
}
$seen = @{}
for ($i=0; $i -lt [PicoMidiNames]::midiOutGetNumDevs(); $i++) {
    $path = [PicoMidiNames]::Path($i)
    $interface = '?'
    if ($path -match 'vid_cafe&pid_4066&mi_(00|02|04|06|08|0a)[#&\\]') {
        $interface = 'MI_' + $Matches[1].ToUpperInvariant()
    }
    $ansi = [PicoMidiNames]::Name($i,$false)
    $seen[$ansi] = 1 + [int]$seen[$ansi]
    [pscustomobject]@{
        WinMM = $i
        PicoUSB = $interface
        ANSI = $ansi
        Occurrence = $seen[$ansi]
        Unicode = [PicoMidiNames]::Name($i,$true)
        Path = $path
    }
}
