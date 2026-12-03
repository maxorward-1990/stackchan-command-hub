<#
  Camera test: webcam video+audio (Hama C-800) and the robot's USB log, started together and stopped when the
  owner says "klar" (no fixed length). Ask the owner whether they are ready before "start".
    powershell -ExecutionPolicy Bypass -File tools/camera-test.ps1 start [-Name run6] [-MaxSeconds 600]
    powershell -ExecutionPolicy Bypass -File tools/camera-test.ps1 stop
  Video is Matroska (.mkv), so stopping ffmpeg at any moment leaves a playable file; robot-log.ps1 flushes each line.
  Output: %TEMP%\stackchan-logs\<name>.mkv and the robot-*.log that robot-log.ps1 writes; "stop" prints key log lines.
#>
param(
  [Parameter(Position = 0)][ValidateSet('start', 'stop')][string]$Mode = 'start',
  [string]$Name = ('cam-' + (Get-Date -Format 'yyyyMMdd-HHmmss')),
  [int]$MaxSeconds = 600
)
$ErrorActionPreference = 'Stop'
$dir = Join-Path $env:TEMP 'stackchan-logs'
New-Item -ItemType Directory -Force $dir | Out-Null
$state = Join-Path $dir 'camera-test.json'
$repo = Split-Path -Parent $PSScriptRoot

if ($Mode -eq 'start') {
  if (Test-Path $state) { throw "A camera test is already running (or was not stopped): run 'stop' first ($state)" }
  $ff = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Recurse -Filter ffmpeg.exe -ErrorAction SilentlyContinue |
        Select-Object -First 1 -ExpandProperty FullName
  if (-not $ff) { throw 'ffmpeg.exe not found (winget install Gyan.FFmpeg)' }
  $log = Start-Process powershell -ArgumentList '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $repo 'tools\robot-log.ps1'), 'capture', '-Seconds', "$($MaxSeconds + 10)" `
         -PassThru -WindowStyle Hidden
  Start-Sleep -Milliseconds 1500
  $video = Join-Path $dir "$Name.mkv"
  $ffArgs = @('-hide_banner', '-loglevel', 'error', '-y', '-f', 'dshow', '-rtbufsize', '300M', '-audio_buffer_size', '50',
              '-video_size', '1024x576', '-framerate', '15', '-vcodec', 'mjpeg',
              '-i', 'video="Hama C-800 Pro QHD":audio="Microphone (Hama C-800 Pro QHD)"',
              '-t', "$MaxSeconds", '-c:v', 'libx264', '-preset', 'veryfast', '-crf', '26', '-c:a', 'aac', '-b:a', '160k', "`"$video`"")
  $rec = Start-Process $ff -ArgumentList $ffArgs -PassThru -WindowStyle Hidden
  @{ logPid = $log.Id; ffPid = $rec.Id; video = $video; started = (Get-Date).ToString('HH:mm:ss.fff') } | ConvertTo-Json | Set-Content $state -Encoding utf8
  "STARTED video=$video max=${MaxSeconds}s at $((Get-Date).ToString('HH:mm:ss'))"
  exit 0
}

if (-not (Test-Path $state)) { throw 'No camera test is running' }
$s = Get-Content $state -Raw | ConvertFrom-Json
foreach ($id in @($s.ffPid, $s.logPid)) { try { Stop-Process -Id $id -Force -ErrorAction Stop } catch {} }
Start-Sleep -Milliseconds 800
Remove-Item $state
$logFile = (Get-ChildItem (Join-Path $dir 'robot-*.log') | Sort-Object LastWriteTime | Select-Object -Last 1).FullName
"STOPPED started=$($s.started) video=$($s.video)"
"LOG $logFile"
Get-Content $logFile | Select-String -Pattern '\[WAKE\] (detected|listening|memory phase=loaded|problem|mic start)|\[START\] (mode|lost|buffer)|\[STOP|\[DU\]|\[REAKTION\] goodbye|MEMGUARD|STALL|Guru|panic|i2s|failed|end_session requested|disconnect reason|setup error|GeminiLive: (closed|error)' |
  ForEach-Object { $_.Line }
