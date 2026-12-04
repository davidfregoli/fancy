using System;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.ServiceProcess;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Win32;

internal sealed class Receiver : ServiceBase {
    internal const int MaxBytes = 12 * 256;
    readonly object gate = new object();
    readonly Stopwatch clock = Stopwatch.StartNew();
    readonly HttpListener listener = new HttpListener();
    string authorization;
    Session current;
    Timer expiry;
    volatile bool stopping;

    Receiver() { ServiceName = "FancyInputSwitch"; CanShutdown = true; CanHandleSessionChangeEvent = true; }
    protected override void OnStart(string[] args) {
        int port = (int)Registry.GetValue(@"HKEY_LOCAL_MACHINE\SOFTWARE\FancyInputSwitch", "Port", 0);
        string key = File.ReadAllText(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "pairing.key")).Trim();
        if (Convert.FromBase64String(key).Length != 32 || port < 1 || port > 65535)
            throw new InvalidDataException("Invalid pairing or port");
        authorization = "Bearer " + key;
        listener.Prefixes.Add("http://127.0.0.1:" + port + "/");
        listener.Start();
        expiry = new Timer(delegate { lock (gate) Expire(); }, null, 250, 250);
        Listen();
    }
    async void Listen() {
        while (!stopping) {
            try { Handle(await listener.GetContextAsync().ConfigureAwait(false)); }
            catch (ObjectDisposedException) { return; }
            catch (HttpListenerException) { if (stopping) return; throw; }
        }
    }
    void CloseSession() {
        if (current != null) current.Dispose();
        current = null;
    }
    void Expire() {
        if (current != null && clock.ElapsedMilliseconds - current.LastSeen >= Session.LeaseMs) CloseSession();
    }
    protected override void OnSessionChange(SessionChangeDescription change) {
        if (change.Reason == SessionChangeReason.SessionLock || change.Reason == SessionChangeReason.SessionLogoff ||
            change.Reason == SessionChangeReason.ConsoleDisconnect) lock (gate) CloseSession();
    }
    protected override void OnShutdown() { OnStop(); }
    protected override void OnStop() {
        stopping = true;
        listener.Close();
        if (expiry != null) expiry.Dispose();
        lock (gate) CloseSession();
    }

    bool Authorized(string candidate) {
        if (candidate == null || candidate.Length != authorization.Length) return false;
        int diff = 0;
        for (int i = 0; i < candidate.Length; i++) diff |= candidate[i] ^ authorization[i];
        return diff == 0;
    }
    async void Handle(HttpListenerContext context) {
        var req = context.Request;
        var res = context.Response;
        try {
            res.Headers["Cache-Control"] = "no-store";
            if (!IPAddress.IsLoopback(req.LocalEndPoint.Address) || !IPAddress.IsLoopback(req.RemoteEndPoint.Address)) {
                res.StatusCode = 403; return;
            }
            string path = req.Url.AbsolutePath;
            if (req.HttpMethod == "GET" && (path == "/" || path == "/health")) {
                res.StatusCode = 200; return;
            }
            if (!Authorized(req.Headers["Authorization"])) { res.StatusCode = 401; return; }
            if (req.HttpMethod != "POST") { res.StatusCode = 405; return; }
            long size = req.ContentLength64;
            if (size < 0 || size > MaxBytes || size % 12 != 0) { res.StatusCode = 400; return; }
            byte[] events = new byte[(int)size];
            int offset = 0;
            while (offset < size) {
                int n = await req.InputStream.ReadAsync(events, offset, events.Length - offset).ConfigureAwait(false);
                if (n == 0) { res.StatusCode = 400; return; }
                offset += n;
            }
            // Session operations are serialized, including their acknowledgements from the desktop.
            string id;
            lock (gate) res.StatusCode = Dispatch(path, events, out id);
            if (id != null) {
                byte[] body = Encoding.ASCII.GetBytes(id);
                res.ContentLength64 = body.Length;
                await res.OutputStream.WriteAsync(body, 0, body.Length).ConfigureAwait(false);
            }
        } catch (Exception) {
            try { res.StatusCode = 503; } catch (InvalidOperationException) { } catch (HttpListenerException) { }
        } finally {
            try { res.Close(); } catch (HttpListenerException) { } catch (ObjectDisposedException) { }
        }
    }
    int Dispatch(string path, byte[] data, out string id) {
        id = null;
        if (stopping) return 503;
        Expire();
        if (path == "/v1/open") {
            if (data.Length != 0) return 400;
            if (current != null) return 409;
            current = Session.Open();
            current.LastSeen = clock.ElapsedMilliseconds;
            id = current.Id;
            return 201;
        }
        string[] parts = path.Split('/');
        if (parts.Length != 4 || parts[1] != "v1") return 404;
        if (current == null || parts[2] != current.Id) return 410;
        if (parts[3] == "close") {
            CloseSession();
            return 204;
        }
        uint sequence;
        if (!UInt32.TryParse(parts[3], out sequence) || sequence != current.Next) return 409;
        try { current.Deliver(data); }
        catch { CloseSession(); throw; }
        current.Next++;
        current.LastSeen = clock.ElapsedMilliseconds;
        return 204;
    }
    static int Main(string[] args) {
        if (args.Length == 2 && args[0] == "--desktop") {
            try { Desktop.Run(args[1]); return 0; }
            catch (IOException) { return 0; }
            catch (Exception) { return 1; }
        }
        if (args.Length != 0) return 2;
        ServiceBase.Run(new Receiver());
        return 0;
    }
}
