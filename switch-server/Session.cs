using System;
using System.ComponentModel;
using System.IO;
using System.IO.Pipes;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Text;
using System.Threading.Tasks;
using Microsoft.Win32.SafeHandles;

internal sealed class Session : IDisposable {
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)]
    struct Startup {
        public int cb; public string reserved, desktop, title;
        public int x, y, width, height, cols, rows, fill, flags;
        public short show, reservedSize;
        public IntPtr reservedData, stdin, stdout, stderr;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct ProcessInfo { public IntPtr process, thread; public uint pid, tid; }
    [DllImport("Wtsapi32", SetLastError=true)]
    static extern bool WTSQueryUserToken(uint session, out IntPtr token);
    [DllImport("advapi32", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool CreateProcessAsUser(IntPtr token, string exe, StringBuilder args, IntPtr pa, IntPtr ta,
        bool inherit, uint flags, IntPtr environment, string cwd, ref Startup startup, out ProcessInfo info);
    [DllImport("userenv", SetLastError=true)] static extern bool CreateEnvironmentBlock(out IntPtr block, IntPtr token, bool inherit);
    [DllImport("userenv")] static extern bool DestroyEnvironmentBlock(IntPtr block);
    [DllImport("kernel32")] static extern uint WaitForSingleObject(IntPtr handle, uint timeout);
    [DllImport("kernel32")] static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32")] static extern bool GetNamedPipeClientProcessId(SafePipeHandle pipe, out uint pid);

    readonly NamedPipeServerStream pipe;
    IntPtr child;
    internal readonly string Id = Guid.NewGuid().ToString("N");
    internal uint Next;
    internal long LastSeen;
    internal const int LeaseMs = 2500;

    Session(NamedPipeServerStream pipe) { this.pipe = pipe; }
    static void Wait(Task task, int timeout) {
        if (!task.Wait(timeout)) throw new IOException("Console helper timed out");
    }
    internal static Session Open() {
        IntPtr token;
        if (!WTSQueryUserToken(Desktop.WTSGetActiveConsoleSessionId(), out token))
            throw new Win32Exception();
        Session session = null;
        try {
            string name = "Fancy.Switch." + Guid.NewGuid().ToString("N");
            var acl = new PipeSecurity();
            using (var user = new WindowsIdentity(token))
                acl.AddAccessRule(new PipeAccessRule(user.User, PipeAccessRights.ReadWrite, AccessControlType.Allow));
            acl.AddAccessRule(new PipeAccessRule(new SecurityIdentifier(WellKnownSidType.LocalSystemSid, null),
                PipeAccessRights.FullControl, AccessControlType.Allow));
            session = new Session(new NamedPipeServerStream(name, PipeDirection.InOut, 1,
                PipeTransmissionMode.Byte, PipeOptions.Asynchronous, 4096, 4096, acl));
            string exe = Assembly.GetExecutingAssembly().Location;
            var startup = new Startup { cb = Marshal.SizeOf(typeof(Startup)), desktop = @"winsta0\default" };
            ProcessInfo info;
            IntPtr environment;
            if (!CreateEnvironmentBlock(out environment, token, false)) throw new Win32Exception();
            try {
                if (!CreateProcessAsUser(token, exe, new StringBuilder("\"" + exe + "\" --desktop " + name),
                        IntPtr.Zero, IntPtr.Zero, false, 0x08000400, environment,
                        Path.GetDirectoryName(exe), ref startup, out info)) throw new Win32Exception();
            } finally { DestroyEnvironmentBlock(environment); }
            CloseHandle(info.thread);
            session.child = info.process;
            Wait(session.pipe.WaitForConnectionAsync(), 3000);
            uint peer;
            if (!GetNamedPipeClientProcessId(session.pipe.SafePipeHandle, out peer) || peer != info.pid)
                throw new IOException("Unexpected console helper");
            session.Deliver(new byte[0]); // Confirm the user's desktop can receive input.
            return session;
        } catch {
            if (session != null) session.Dispose();
            throw;
        } finally { CloseHandle(token); }
    }

    internal void Deliver(byte[] events) {
        byte[] frame = new byte[4 + events.Length];
        BitConverter.GetBytes(events.Length).CopyTo(frame, 0);
        events.CopyTo(frame, 4);
        Wait(pipe.WriteAsync(frame, 0, frame.Length), 1000);
        var ack = pipe.ReadAsync(frame, 0, 1);
        Wait(ack, 1000);
        if (ack.Result != 1 || frame[0] != 1) throw new IOException("Desktop disconnected");
    }
    public void Dispose() {
        pipe.Dispose();
        if (child != IntPtr.Zero) {
            // EOF makes the helper release held input before the next session starts.
            WaitForSingleObject(child, 1500);
            CloseHandle(child);
            child = IntPtr.Zero;
        }
    }
}
