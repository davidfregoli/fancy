<#
Shows the Corsair HS80 RGB Wireless auto-off timer. This is a read-only check:
to change the timer, edit headset_sleep_minutes in fancy.cfg.

The headset must be on and connected through its wireless dongle. Safe to run
alongside Fancy and does not need administrator access.

Uses the same HID framing as ..\src\hs80.c, on the paired headset (channel 1):
  request  02 09 02 <property> 00
  reply    01 01 02 <status> <value, uint32 LE>   status: 0 = OK
  property 0x0D = timer enabled, 0x0E = timer duration in milliseconds
#>
$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

public static class Hs80 {
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern SafeFileHandle CreateFileW(string path, uint access, uint share, IntPtr security, uint disposition, uint flags, IntPtr template);
    [DllImport("hid.dll")] static extern bool HidD_GetPreparsedData(SafeFileHandle file, out IntPtr data);
    [DllImport("hid.dll")] static extern bool HidD_FreePreparsedData(IntPtr data);
    [DllImport("hid.dll")] static extern int HidP_GetCaps(IntPtr data, out Caps caps);

    [StructLayout(LayoutKind.Sequential)]
    struct Caps {
        public ushort Usage, UsagePage, InputLength, OutputLength, FeatureLength;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 27)] public ushort[] Rest;
    }

    const uint OPEN_EXISTING = 3, SHARE_READ_WRITE = 3, READ_WRITE = 0xC0000000, OVERLAPPED = 0x40000000;
    const byte GET_PROPERTY = 2;

    public static bool IsCommandInterface(string path) {
        using (var file = CreateFileW(path, 0, SHARE_READ_WRITE, IntPtr.Zero, OPEN_EXISTING, 0, IntPtr.Zero)) {
            IntPtr data;
            Caps caps;
            if (file.IsInvalid || !HidD_GetPreparsedData(file, out data)) return false;
            HidP_GetCaps(data, out caps);
            HidD_FreePreparsedData(data);
            return caps.UsagePage == 0xFF42 && caps.Usage == 1 && caps.InputLength == 64 && caps.OutputLength == 64;
        }
    }

    public static uint Get(string path, byte property) {
        var handle = CreateFileW(path, READ_WRITE, SHARE_READ_WRITE, IntPtr.Zero, OPEN_EXISTING, OVERLAPPED, IntPtr.Zero);
        if (handle.IsInvalid) throw new IOException("Could not open the HS80 receiver, error " + Marshal.GetLastWin32Error());
        using (var stream = new FileStream(handle, FileAccess.ReadWrite, 64, true)) {
            var packet = new byte[64];
            packet[0] = 2; packet[1] = 9; packet[2] = GET_PROPERTY; packet[3] = property;
            stream.Write(packet, 0, 64);
            stream.Flush();
            var reply = new byte[64];
            for (int i = 0; i < 8; i++) { // Skip replies meant for other commands.
                var read = stream.BeginRead(reply, 0, 64, null, null);
                if (!read.AsyncWaitHandle.WaitOne(600)) throw new IOException("No reply from the headset. Is it switched on?");
                if (stream.EndRead(read) != 64 || reply[0] != 1 || reply[1] != 1 || reply[2] != GET_PROPERTY) continue;
                if (reply[3] != 0) throw new IOException("The headset rejected the command, status 0x" + reply[3].ToString("X2"));
                return BitConverter.ToUInt32(reply, 4);
            }
            throw new IOException("No matching reply from the headset.");
        }
    }
}
'@

$ENABLED = 0x0D; $DURATION = 0x0E

$hidInterface = '{4d1e55b2-f16f-11cf-88cb-001111000030}'
$path = Get-PnpDevice -PresentOnly -Class HIDClass |
    Where-Object { $_.InstanceId -match '^HID\\VID_1B1C&PID_0A6B' } |
    ForEach-Object { '\\?\' + ($_.InstanceId -replace '\\', '#').ToLower() + '#' + $hidInterface } |
    Where-Object { [Hs80]::IsCommandInterface($_) } |
    Select-Object -First 1
if (-not $path) { throw 'HS80 wireless receiver not found.' }

# Fancy polls the same interface, so a lone reply could be the answer to its
# question. Two matching reads in a row rule that out.
function Read-Property([byte]$property) {
    $previous = $null
    for ($i = 0; $i -lt 6; $i++) {
        $value = [Hs80]::Get($path, $property)
        if ($value -eq $previous) { return $value }
        $previous = $value
        Start-Sleep -Milliseconds 100
    }
    throw "Unstable replies for property $property."
}

$duration = Read-Property $DURATION
'Duration: {0:0.##} min ({1} ms)' -f ($duration / 60000), $duration
"Timer enabled: $((Read-Property $ENABLED) -eq 1)"
