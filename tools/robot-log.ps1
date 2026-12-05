<#
Robot USB console tool (StackChan Gemini firmware).

  capture: read the robot's USB serial console and save it to a timestamped file
           in $env:TEMP\stackchan-logs (DTR on/RTS off so opening the port never resets the robot).
  send:    send commands (same line protocol as Command Hub WebSerial), print every line the robot
           writes meanwhile and stop after the last "API #id" answer or -Seconds. "GET /api/x" and
           "POST /api/x {json}" are wrapped as "api #cN ..."; other text (e.g. "help") is sent as is.
  filter:  print only relevant lines ([DU], [ROBOT], [START], [REAKTION], [WAKE] detected, [BOOT], errors)
           from the newest log or from -File.

Examples:
  powershell -File tools/robot-log.ps1 capture -Seconds 60          # COM5 by default, 0 = until Ctrl+C
  powershell -File tools/robot-log.ps1 send 'GET /api/status'
  powershell -File tools/robot-log.ps1 send -Seconds 8 'GET /api/runtime' 'help'
  powershell -File tools/robot-log.ps1 send -CommandFile cmds.txt -Watch 10   # JSON bodies: one command per line, keep logging 10 s after the answers
  powershell -File tools/robot-log.ps1 filter -Extra 'TID|lost_ms'

Only one program can hold the port: disconnect Command Hub (USB) first. Never prints secrets on purpose,
but /api/secrets answers are redacted by the firmware only; do not paste them anywhere.
#>
param(
  [Parameter(Position = 0)][ValidateSet('capture', 'send', 'filter')][string]$Mode = 'capture',
  [Parameter(Position = 1, ValueFromRemainingArguments = $true)][string[]]$Command = @(),
  [string]$Port = 'COM5',
  [int]$Baud = 115200,
  [int]$Seconds = 0,
  [int]$Watch = 0,
  [string]$CommandFile = '',
  [string]$File = '',
  [string]$Extra = '',
  [switch]$Filtered,
  [switch]$Sequential  # send: wait for each API answer before the next command (large chunk uploads)
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8  # å/ä/ö in printed lines
$LogDir = Join-Path $env:TEMP 'stackchan-logs'
New-Item -ItemType Directory -Force $LogDir | Out-Null

$Pattern = '\[(DU|ROBOT|START|REAKTION|BOOT)\]|\[WAKE\].*detected|error|fel[: ]|fail|misslyck|panic|abort|watchdog|guru|backtrace|assert|overflow|timeout'
if ($Extra) { $Pattern = "$Pattern|$Extra" }

# Harmless fields (failures=0, empty error=) must not count as errors.
function Test-Relevant([string]$line) {
  ($line -replace 'failures=0|fallbacks=0|error=(\s|$)', '') -match $Pattern
}

if ($Mode -eq 'filter') {
  if (-not $File) {
    $latest = Get-ChildItem $LogDir -Filter 'robot-*.log' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $latest) { throw "No logs in $LogDir" }
    $File = $latest.FullName
  }
  Write-Output "# $File"
  Get-Content -LiteralPath $File -Encoding UTF8 | Where-Object { Test-Relevant $_ }
  exit 0
}

# Windows PowerShell 5.1 strips " from native arguments, so JSON bodies go through -CommandFile (one command per line).
if ($CommandFile) { $Command += @(Get-Content -LiteralPath $CommandFile -Encoding UTF8 | Where-Object { $_.Trim() -and -not $_.StartsWith('#') }) }
if ($Mode -eq 'send' -and $Command.Count -eq 0) { throw 'send needs at least one command' }
if ($Seconds -le 0) { $Seconds = if ($Mode -eq 'send') { 10 } elseif ($PSBoundParameters.ContainsKey('Seconds')) { 0 } else { 60 } }

$out = Join-Path $LogDir ("robot-{0}.log" -f (Get-Date -Format 'yyyyMMdd-HHmmss'))
# ESP32-S3 USB-Serial-JTAG resets on RTS=1/DTR=0 and enters ROM download mode when DTR=1 as RTS falls.
# .NET SerialPort.Open() first applies a DCB with DTR off and RTS as Windows left it (often on), then raises
# DTR: exactly that reset/download sequence. So open with Win32 directly and set DTR=1/RTS=0 in the first and
# only SetCommState; DTR=1/RTS=0 is reachable from every line state without passing RTS=1/DTR=0.
Add-Type -TypeDefinition @'
using System; using System.IO; using System.Text; using System.Collections.Generic;
using System.ComponentModel; using System.Runtime.InteropServices; using Microsoft.Win32.SafeHandles;
public class RobotPort : IDisposable {
  [StructLayout(LayoutKind.Sequential)] struct DCB { public uint DCBlength, BaudRate, Flags; public ushort wReserved, XonLim, XoffLim;
    public byte ByteSize, Parity, StopBits; public sbyte XonChar, XoffChar, ErrorChar, EofChar, EvtChar; public ushort wReserved1; }
  [StructLayout(LayoutKind.Sequential)] struct COMMTIMEOUTS { public uint ReadInterval, ReadMultiplier, ReadConstant, WriteMultiplier, WriteConstant; }
  [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
  static extern SafeFileHandle CreateFile(string name, uint access, uint share, IntPtr sec, uint disposition, uint flags, IntPtr template);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool GetCommState(SafeFileHandle h, ref DCB d);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool SetCommState(SafeFileHandle h, ref DCB d);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool SetCommTimeouts(SafeFileHandle h, ref COMMTIMEOUTS t);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool ReadFile(SafeFileHandle h, byte[] b, uint n, out uint read, IntPtr o);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool WriteFile(SafeFileHandle h, byte[] b, uint n, out uint written, IntPtr o);
  SafeFileHandle h; byte[] buf = new byte[4096]; List<byte> pending = new List<byte>();
  public RobotPort(string port, int baud) {
    h = CreateFile(@"\\.\" + port, 0xC0000000, 0, IntPtr.Zero, 3, 0, IntPtr.Zero);
    if (h.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error());
    DCB d = new DCB(); d.DCBlength = (uint)Marshal.SizeOf(d);
    if (!GetCommState(h, ref d)) Fail();
    d.BaudRate = (uint)baud; d.ByteSize = 8; d.Parity = 0; d.StopBits = 0;
    d.Flags = 0x1 | (1u << 4);  // fBinary, DTR_CONTROL_ENABLE, RTS_CONTROL_DISABLE, no flow control
    if (!SetCommState(h, ref d)) Fail();
    COMMTIMEOUTS t = new COMMTIMEOUTS();  // read: return at once with data, else after 300 ms; write: give up after 2 s
    t.ReadInterval = uint.MaxValue; t.ReadMultiplier = uint.MaxValue; t.ReadConstant = 300; t.WriteConstant = 2000;
    if (!SetCommTimeouts(h, ref t)) Fail();
  }
  void Fail() { int e = Marshal.GetLastWin32Error(); h.Dispose(); throw new Win32Exception(e); }
  public void Write(string s) {
    byte[] b = new UTF8Encoding(false).GetBytes(s); uint n;
    if (!WriteFile(h, b, (uint)b.Length, out n, IntPtr.Zero) || n != b.Length) throw new IOException("USB write timed out (" + n + "/" + b.Length + " bytes)");
  }
  // One line without CR, or null when no complete line arrived within ~300 ms.
  public string ReadLine() {
    while (true) {
      int i = pending.IndexOf(10);
      if (i >= 0) { string line = Encoding.UTF8.GetString(pending.GetRange(0, i).ToArray()); pending.RemoveRange(0, i + 1); return line.TrimEnd((char)13); }
      uint n; if (!ReadFile(h, buf, (uint)buf.Length, out n, IntPtr.Zero)) throw new Win32Exception(Marshal.GetLastWin32Error());
      if (n == 0) return null;
      for (int k = 0; k < n; k++) pending.Add(buf[k]);
    }
  }
  public void Dispose() { h.Dispose(); }
}
'@
try { $sp = New-Object RobotPort $Port, $Baud } catch { throw "Could not open $Port (is Command Hub or another program connected?): $($_.Exception.InnerException.Message)" }

$writer = New-Object System.IO.StreamWriter($out, $false, (New-Object System.Text.UTF8Encoding($false)))
$writer.AutoFlush = $true
function Write-Log([string]$text) { $writer.WriteLine(("{0} {1}" -f (Get-Date -Format 'HH:mm:ss.fff'), $text)) }

# Send commands; remember which answer ids to wait for.
$pending = @{}
$n = 0
$id = $null
foreach ($c in $Command) {
  $c = $c.Trim()
  if ($c -match '^(GET|POST|PUT|DELETE)\s+/api/') { $n++; $id = "c$n"; $pending[$id] = $true; $c = "api #$id $c" }
  $sp.Write("$c`n")
  Write-Log ">> $c"
  Write-Output ">> $c"
  if ($Sequential -and $id -and $pending.ContainsKey($id)) {
    # The robot's USB receive buffer cannot hold several 4 KB lines while it writes flash: wait for this answer.
    $until = (Get-Date).AddSeconds(15)
    while ($pending.ContainsKey($id) -and (Get-Date) -lt $until) {
      $line = $sp.ReadLine()
      if ($null -eq $line) { continue }
      Write-Log $line
      if ($line -match '^API #(\w+) ') { Write-Output $line; $pending.Remove($Matches[1]) }
    }
  } else { Start-Sleep -Milliseconds 50 }
  $id = $null
}

$untilText = if ($Seconds -gt 0) { "max $Seconds s" } else { 'until Ctrl+C' }
Write-Output "# $Port -> $out ($untilText)"
$deadline = if ($Seconds -gt 0) { (Get-Date).AddSeconds($Seconds) } else { [datetime]::MaxValue }
$lines = 0
try {
  while ((Get-Date) -lt $deadline) {
    $line = $sp.ReadLine()
    if ($null -eq $line) { continue }
    Write-Log $line
    $lines++
    if ($Mode -eq 'send') {
      Write-Output $line
      if ($line -match '^API #(\w+) ' -and $pending.ContainsKey($Matches[1])) {
        $pending.Remove($Matches[1])
        if ($pending.Count -eq 0) { $deadline = (Get-Date).AddSeconds($Watch) }
      }
    } elseif ($Filtered -and (Test-Relevant $line)) { Write-Output $line }
  }
} finally {
  $writer.Close()
  $sp.Dispose()
  if ($pending.Count -gt 0) { Write-Output "# no answer for: $($pending.Keys -join ', ')" }
  Write-Output "# $lines lines saved to $out"
}
