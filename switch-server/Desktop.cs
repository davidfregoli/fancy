using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Pipes;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text;

// Runs with the console user's token. The service closes the pipe to release all held input.
internal sealed class Desktop {
    [StructLayout(LayoutKind.Sequential)]
    struct Keyboard { public ushort vk, scan; public uint flags, time; public UIntPtr extra; }
    [StructLayout(LayoutKind.Sequential)]
    struct Mouse { public int x, y, data; public uint flags, time; public UIntPtr extra; }
    [StructLayout(LayoutKind.Explicit)]
    struct Payload {
        [FieldOffset(0)] public Keyboard key;
        [FieldOffset(0)] public Mouse mouse;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct Input { public uint type; public Payload payload; }

    [StructLayout(LayoutKind.Sequential)] struct Point { public int x, y; }
    [DllImport("user32")] static extern bool GetCursorPos(out Point point);
    [DllImport("user32")] static extern int GetSystemMetrics(int metric);
    [DllImport("user32")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32")] static extern uint SendInput(uint count, Input[] inputs, int size);
    [DllImport("user32")] static extern IntPtr OpenInputDesktop(uint flags, bool inherit, uint access);
    [DllImport("user32")] static extern bool CloseDesktop(IntPtr desktop);
    [DllImport("user32", CharSet=CharSet.Unicode)]
    static extern bool GetUserObjectInformation(IntPtr h, int index, StringBuilder value, int size, out int needed);
    [DllImport("kernel32")] internal static extern uint WTSGetActiveConsoleSessionId();

    static bool Available(int session) {
        if (WTSGetActiveConsoleSessionId() != session) return false;
        IntPtr desktop = OpenInputDesktop(0, false, 1); // DESKTOP_READOBJECTS
        if (desktop == IntPtr.Zero) return false;
        try {
            int size;
            var name = new StringBuilder(64);
            return GetUserObjectInformation(desktop, 2, name, name.Capacity * 2, out size)
                && String.Equals(name.ToString(), "Default", StringComparison.OrdinalIgnoreCase);
        } finally { CloseDesktop(desktop); }
    }

    static readonly uint[] ButtonDown = { 0, 2, 8, 32, 128, 128 };
    static readonly uint[] ButtonUp = { 0, 4, 16, 64, 256, 256 };
    readonly Dictionary<int, Input> held = new Dictionary<int, Input>();
    readonly int session = Process.GetCurrentProcess().SessionId;

    static void Send(Input input) {
        if (SendInput(1, new[] { input }, Marshal.SizeOf(typeof(Input))) != 1)
            throw new IOException("Windows declined desktop input");
    }
    // Source deltas are already accelerated screen pixels. Address the target pixel
    // on the entire virtual desktop so Windows does not accelerate them a second time.
    static int Absolute(long pixel, int origin, int length) {
        long bounded = Math.Max(0L, Math.Min(length - 1L, pixel - origin));
        return (int)((bounded * 65536 + 32768) / length);
    }
    void Apply(byte[] data, int offset) {
        int kind = BitConverter.ToInt32(data, offset), a = BitConverter.ToInt32(data, offset + 4);
        int b = BitConverter.ToInt32(data, offset + 8), id = -1;
        bool up = false;
        Input input = new Input(), release;
        switch (kind) {
        case 1:
            if (a <= 0 || a > 254 || b < 0 || b > 1023) throw new InvalidDataException();
            int scan = b & 255;
            // Pause and PrintScreen have multi-byte scan sequences. Deliver those by VK.
            bool byScan = scan != 0 && a != 0x13 && a != 0x2c && a != 0xe7;
            input.type = 1;
            input.payload.key.vk = (ushort)(byScan ? 0 : a);
            input.payload.key.scan = (ushort)scan;
            up = (b & 512) != 0;
            input.payload.key.flags = (uint)((byScan ? 8 : 0) | ((b >> 8) & 1) | (up ? 2 : 0));
            id = byScan ? 256 + (b & 511) : a;
            release = input;
            release.payload.key.flags |= 2;
            break;
        case 2:
            Point position;
            if (!GetCursorPos(out position)) throw new IOException("Desktop pointer unavailable");
            input.payload.mouse.x = Absolute((long)position.x + a, GetSystemMetrics(76), GetSystemMetrics(78));
            input.payload.mouse.y = Absolute((long)position.y + b, GetSystemMetrics(77), GetSystemMetrics(79));
            input.payload.mouse.flags = 0xc001; // MOVE | VIRTUALDESK | ABSOLUTE
            Send(input);
            return;
        case 3:
            if (a < 1 || a > 5 || (b != 0 && b != 1)) throw new InvalidDataException();
            id = 1024 + a;
            up = b != 0;
            input.payload.mouse.data = a > 3 ? a - 3 : 0;
            input.payload.mouse.flags = up ? ButtonUp[a] : ButtonDown[a];
            release = input;
            release.payload.mouse.flags = ButtonUp[a];
            break;
        case 4:
        case 5:
            input.payload.mouse.flags = kind == 4 ? 0x800u : 0x1000u;
            input.payload.mouse.data = a;
            Send(input);
            return;
        default:
            throw new InvalidDataException();
        }
        Send(input);
        if (up) held.Remove(id);
        else held[id] = release;
    }

    internal static void Run(string pipeName) {
        SetThreadDpiAwarenessContext(new IntPtr(-4)); // PER_MONITOR_AWARE_V2
        using (var pipe = new NamedPipeClientStream(".", pipeName, PipeDirection.InOut,
                PipeOptions.None, TokenImpersonationLevel.Identification))
        using (var input = new BinaryReader(pipe)) {
            pipe.Connect(3000);
            var desktop = new Desktop();
            try {
                while (desktop.session != 0 && Available(desktop.session)) {
                    int size = input.ReadInt32();
                    if (size < 0 || size > Receiver.MaxBytes || size % 12 != 0) break;
                    byte[] data = input.ReadBytes(size);
                    if (data.Length != size || !Available(desktop.session)) break;
                    for (int i = 0; i < size; i += 12) desktop.Apply(data, i);
                    pipe.WriteByte(1);
                }
            } finally {
                foreach (Input release in desktop.held.Values)
                    SendInput(1, new[] { release }, Marshal.SizeOf(typeof(Input)));
            }
        }
    }
}
