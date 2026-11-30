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
  [switch]$Filtered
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
$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud, 'None', 8, 'One'
# ESP32-S3 USB-Serial-JTAG resets on RTS=1/DTR=0. Windows may keep the line state of the previous program
# (Chrome leaves DTR=1/RTS=1); opening with both off could drop DTR before RTS and reboot the robot.
# DTR=1/RTS=0 is reachable from every state without passing RTS=1/DTR=0, and closing then gives 0/0.
$sp.DtrEnable = $true
$sp.RtsEnable = $false
$sp.Encoding = New-Object System.Text.UTF8Encoding($false)
$sp.ReadTimeout = 300
$sp.NewLine = "`n"
try { $sp.Open() } catch { throw "Could not open $Port (is Command Hub or another program connected?): $($_.Exception.Message)" }

$writer = New-Object System.IO.StreamWriter($out, $false, (New-Object System.Text.UTF8Encoding($false)))
$writer.AutoFlush = $true
function Write-Log([string]$text) { $writer.WriteLine(("{0} {1}" -f (Get-Date -Format 'HH:mm:ss.fff'), $text)) }

# Send commands; remember which answer ids to wait for.
$pending = @{}
$n = 0
foreach ($c in $Command) {
  $c = $c.Trim()
  if ($c -match '^(GET|POST|PUT|DELETE)\s+/api/') { $n++; $id = "c$n"; $pending[$id] = $true; $c = "api #$id $c" }
  $sp.Write("$c`n")
  Write-Log ">> $c"
  Write-Output ">> $c"
  Start-Sleep -Milliseconds 50
}

$untilText = if ($Seconds -gt 0) { "max $Seconds s" } else { 'until Ctrl+C' }
Write-Output "# $Port -> $out ($untilText)"
$deadline = if ($Seconds -gt 0) { (Get-Date).AddSeconds($Seconds) } else { [datetime]::MaxValue }
$lines = 0
try {
  while ((Get-Date) -lt $deadline) {
    try { $line = $sp.ReadLine() } catch [System.TimeoutException] { continue }
    $line = $line.TrimEnd("`r")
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
  $sp.Close()
  if ($pending.Count -gt 0) { Write-Output "# no answer for: $($pending.Keys -join ', ')" }
  Write-Output "# $lines lines saved to $out"
}
