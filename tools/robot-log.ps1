<#
Robot USB log reader (StackChan Gemini firmware).

  capture: read the robot's USB serial console and save it to a timestamped file
           in $env:TEMP\stackchan-logs (DTR/RTS stay off so opening the port does not reset the robot).
  filter:  print only relevant lines ([DU], [ROBOT], [START], [REAKTION], [WAKE] detected, [BOOT], errors)
           from the newest log or from -File.

Examples:
  powershell -File tools/robot-log.ps1 capture -Seconds 60          # COM5 by default
  powershell -File tools/robot-log.ps1 capture -Seconds 0           # until Ctrl+C
  powershell -File tools/robot-log.ps1 filter
  powershell -File tools/robot-log.ps1 filter -File C:\path\robot.log -Extra 'TID|lost_ms'

Only one program can hold the port: disconnect Command Hub (USB) first.
#>
param(
  [Parameter(Position = 0)][ValidateSet('capture', 'filter')][string]$Mode = 'capture',
  [string]$Port = 'COM5',
  [int]$Baud = 115200,
  [int]$Seconds = 60,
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

function Select-Relevant([string]$path) {
  Get-Content -LiteralPath $path -Encoding UTF8 | Where-Object { Test-Relevant $_ }
}

if ($Mode -eq 'filter') {
  if (-not $File) {
    $latest = Get-ChildItem $LogDir -Filter 'robot-*.log' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $latest) { throw "No logs in $LogDir" }
    $File = $latest.FullName
  }
  Write-Output "# $File"
  Select-Relevant $File
  exit 0
}

$out = Join-Path $LogDir ("robot-{0}.log" -f (Get-Date -Format 'yyyyMMdd-HHmmss'))
$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud, 'None', 8, 'One'
$sp.DtrEnable = $false
$sp.RtsEnable = $false
$sp.Encoding = [System.Text.Encoding]::UTF8
$sp.ReadTimeout = 500
$sp.NewLine = "`n"
try { $sp.Open() } catch { throw "Could not open $Port (is Command Hub or another program connected?): $($_.Exception.Message)" }

$writer = New-Object System.IO.StreamWriter($out, $false, (New-Object System.Text.UTF8Encoding($false)))
$writer.AutoFlush = $true
Write-Output "# Logging $Port -> $out ($(if ($Seconds -gt 0) { "$Seconds s" } else { 'until Ctrl+C' }))"
$deadline = if ($Seconds -gt 0) { (Get-Date).AddSeconds($Seconds) } else { [datetime]::MaxValue }
$lines = 0
try {
  while ((Get-Date) -lt $deadline) {
    try { $line = $sp.ReadLine() } catch [System.TimeoutException] { continue }
    $line = $line.TrimEnd("`r")
    $writer.WriteLine(("{0} {1}" -f (Get-Date -Format 'HH:mm:ss.fff'), $line))
    $lines++
    if ($Filtered -and (Test-Relevant $line)) { Write-Output $line }
  }
} finally {
  $writer.Close()
  $sp.Close()
  Write-Output "# $lines lines saved to $out"
}
