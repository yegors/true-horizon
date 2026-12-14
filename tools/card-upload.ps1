param(
    [Parameter(Mandatory)][string]$File,    # The file on this computer.
    [Parameter(Mandatory)][string]$Path,    # Where it goes on the card, e.g. terrain/obstacles.bin.
    # 'usb' (the default) uses the panel's own USB port (the USB 2.0 socket), which must be running;
    # or name a port, such as the UART bridge's. The panel's own port runs once USB disk has
    # been opened or `u` has been sent on the UART link, until the panel restarts.
    [string]$Port = 'usb',
    [int]$Baud = 460800  # UART only: 115200 or 460800. At 921600 the bridge garbles bytes (the CRC catches it).
)
# Puts a file onto the CrowPanel's SD card over USB, while the panel runs. See
# firmware/panel/CardUpload.h for the other end. On the panel's own USB the file goes in
# 64 KB blocks, limited by the card; on the UART bridge in 2 KB blocks at about 27 KB/s.
$ErrorActionPreference = 'Stop'
if ($Port -eq 'usb') {
    # The panel's TinyUSB serial port: Espressif's vendor ID, but not a chip's own Serial/JTAG (1001).
    $found = @(Get-CimInstance Win32_PnPEntity -Filter "PNPClass = 'Ports'" |
        Where-Object { $_.PNPDeviceID -match '^USB\\VID_303A&PID_(?!1001)' -and $_.Name -match '\((COM\d+)\)' } |
        ForEach-Object { $Matches[1] })
    if ($found.Count -gt 1) { throw "Found $($found.Count) panel USB ports ($found); name one with -Port." }
    if ($found.Count -eq 1) {
        $Port = $found[0]
        "Panel USB on $Port"
    } else {
        throw "The panel's own USB port is not running. Send u on the UART link first, or name the UART port with -Port."
    }
}
# The panel's own USB answers only a port with DTR raised (its serial port counts nobody as listening
# without it); on the UART bridge DTR or RTS would reset the panel.
$own = [bool](Get-CimInstance Win32_PnPEntity -Filter "PNPClass = 'Ports'" |
    Where-Object { $_.PNPDeviceID -match '^USB\\VID_303A&PID_(?!1001)' -and $_.Name -match "\($Port\)" })
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.IO.Ports;
using System.Text;
public static class CardUpload {
    static uint[] table;
    public static uint Crc32(byte[] data) {
        if (table == null) {
            table = new uint[256];
            for (uint i = 0; i < 256; i++) {
                uint c = i;
                for (int k = 0; k < 8; k++) c = (c & 1) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                table[i] = c;
            }
        }
        uint crc = 0xFFFFFFFFu;
        foreach (byte b in data) crc = table[(crc ^ b) & 0xFF] ^ (crc >> 8);
        return ~crc;
    }
    static bool own;  // The panel's own USB port, not the UART bridge.
    static SerialPort Open(string port, int baud) {
        var s = new SerialPort(port, baud);
        s.DtrEnable = own;  // On the bridge either would reset the panel; its own USB needs DTR to answer.
        s.RtsEnable = false;
        s.ReadTimeout = 200;
        s.WriteTimeout = 5000;
        s.Encoding = Encoding.ASCII;
        s.Open();
        return s;
    }
    // Waits for a line from the panel that starts with `prefix`, passing over its other reports.
    static string Await(SerialPort s, StringBuilder pending, string prefix, int ms) {
        var until = DateTime.UtcNow.AddMilliseconds(ms);
        while (DateTime.UtcNow < until) {
            try { pending.Append(s.ReadExisting()); } catch (TimeoutException) { }
            string text = pending.ToString();
            int nl;
            while ((nl = text.IndexOf('\n')) >= 0) {
                string line = text.Substring(0, nl).TrimEnd('\r');
                text = text.Substring(nl + 1);
                if (line.StartsWith("PANEL UPLOAD")) {
                    pending.Clear().Append(text);
                    if (line.StartsWith(prefix)) return line;
                    if (line.StartsWith("PANEL UPLOAD failed")) throw new Exception(line);
                }
            }
            pending.Clear().Append(text);
            System.Threading.Thread.Sleep(2);
        }
        string heard = pending.ToString();
        if (heard.Length > 120) heard = heard.Substring(heard.Length - 120);
        throw new TimeoutException("no '" + prefix + "' from the panel; last heard: " +
                                   heard.Replace("\r", "\\r").Replace("\n", "\\n"));
    }
    public static void Send(string file, string path, string port, int baud, bool ownUsb) {
        own = ownUsb;
        byte[] data = File.ReadAllBytes(file);
        uint crc = Crc32(data);
        var pending = new StringBuilder();
        var s = Open(port, 115200);
        try {
            s.DiscardInBuffer();
            s.Write(string.Format("U{0} {1} {2:x8} {3}\n", path, data.Length, crc, baud));
            // The panel's own USB has no baud: it answers 115200, and the port stays open.
            string switching = Await(s, pending, "PANEL UPLOAD switching", 3000);
            baud = int.Parse(switching.Substring(switching.IndexOf("baud=") + 5));
        } catch { s.Close(); throw; }
        if (baud != 115200) {
            System.Threading.Thread.Sleep(10);
            s.Close();
            s = Open(port, baud);
            pending.Clear();
        }
        try {
            string ready = Await(s, pending, "PANEL UPLOAD ready", 3000);
            var started = DateTime.UtcNow;
            int block = int.Parse(ready.Substring(ready.IndexOf("block=") + 6));
            int lastShown = -1;
            for (int at = 0; at < data.Length; at += block) {
                int n = Math.Min(block, data.Length - at);
                s.Write(data, at, n);
                if (at + n < data.Length) Await(s, pending, "PANEL UPLOAD ack " + (at + n), 5000);
                int percent = (int)(100L * (at + n) / data.Length);
                if (percent / 10 != lastShown) {
                    lastShown = percent / 10;
                    double kbs = (at + n) / 1024.0 / Math.Max(0.001, (DateTime.UtcNow - started).TotalSeconds);
                    Console.WriteLine("{0,3}%  {1:F0} KB/s", percent, kbs);
                }
            }
            Console.WriteLine(Await(s, pending, "PANEL UPLOAD done", 15000));
            double seconds = (DateTime.UtcNow - started).TotalSeconds;
            Console.WriteLine("{0:F1} s, {1:F0} KB/s", seconds, data.Length / 1024.0 / Math.Max(0.001, seconds));
        } finally { s.Close(); }
    }
}
'@
$full = (Resolve-Path $File).Path
[CardUpload]::Send($full, $Path, $Port, $Baud, $own)
