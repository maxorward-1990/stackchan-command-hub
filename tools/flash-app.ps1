<#
Flash a CI-built StackChan app image over USB (owner-approved helper; run only when the owner says "flasha").

  1. Fetches builds/<Build>-app.bin and builds/<Build>.json from branch firmware-builds (git, no download site).
  2. Refuses unless size and MD5 match the JSON and the JSON address is 0x10000.
  3. Writes the app with esptool at 0x10000 only. The address is fixed in this script: never 0x0,
     never erase (no erase-flash / --erase-all). Bootloader, partitions, LittleFS and model stay untouched.
  4. Captures the boot log briefly and checks that the new version label appears.

Examples:
  powershell -ExecutionPolicy Bypass -File tools/flash-app.ps1                      # list the newest builds
  powershell -ExecutionPolicy Bypass -File tools/flash-app.ps1 -Build v103-ca4543e -DryRun
  powershell -ExecutionPolicy Bypass -File tools/flash-app.ps1 -Build v103-ca4543e  # flash (COM5)
  powershell -ExecutionPolicy Bypass -File tools/flash-app.ps1 -LocalBin C:\Users\max33\scb\firmware\.pio\build\m5stack-cores3\firmware.bin
      # local TEST build (workflow from 2026-12-02): app image only, same fixed address and checks; never released

Needs: py -m pip install esptool. Only one program can hold the port: close Command Hub first.
Test builds may be flashed without a release; release-firmware.yml is still how a build reaches the Hub.
#>
param(
  [string]$Build = '',
  [string]$LocalBin = '',
  [string]$Port = 'COM5',
  [int]$Baud = 921600,
  [int]$BootSeconds = 15,
  [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
$AppAddress = '0x10000'   # fixed on purpose; see firmware-releases.ts address rules
$Repo = Split-Path -Parent $PSScriptRoot
$Ref = 'origin/firmware-builds'

if ($LocalBin) {
  # Local test build: the PlatformIO app image (.pio/build/<env>/firmware.bin), never the merged image that
  # starts with the bootloader. An app image starts with 0xE9 and carries esp_app_desc_t magic 0xABCD5432 (2882360370) at 32.
  if (-not (Test-Path -LiteralPath $LocalBin)) { throw "LocalBin not found: $LocalBin" }
  $Bin = (Resolve-Path -LiteralPath $LocalBin).Path
  if ([IO.Path]::GetFileName($Bin) -ne 'firmware.bin') { throw "LocalBin must be PlatformIO's firmware.bin (app image), got $Bin" }
  $bytes = [IO.File]::ReadAllBytes($Bin)
  $size = $bytes.Length
  if ($size -lt 65536 -or $size -gt 6553600) { throw "size $size is outside the app slot (64 KiB .. 6400 KiB)" }
  if ($bytes[0] -ne 0xE9 -or [BitConverter]::ToUInt32($bytes, 32) -ne [uint32]2882360370) { throw 'not an ESP32 app image (missing app descriptor)' }
  $m = [regex]::Match([Text.Encoding]::ASCII.GetString($bytes), 'custom-v\d+')
  if (-not $m.Success) { throw 'no custom-vNNN firmware label found in the image' }
  $md5 = (Get-FileHash -Algorithm MD5 $Bin).Hash.ToLower()
  $meta = [pscustomobject]@{ version = $m.Value; address = $AppAddress }
  $Build = "local-$($m.Value)"
  Write-Host "OK local test build $($m.Value): $size bytes, MD5 $md5, address $AppAddress ($Bin)"
} else {
git -C $Repo fetch --quiet origin firmware-builds
if ($LASTEXITCODE -ne 0) { throw 'git fetch of firmware-builds failed' }

if ($Build -eq '') {
  Write-Host 'Newest builds on firmware-builds (use -Build <id>):'
  $names = git -C $Repo ls-tree --name-only "$Ref" builds/ | Where-Object { $_ -like '*.json' }
  $names | ForEach-Object {
    $m = git -C $Repo show "${Ref}:$_" | ConvertFrom-Json
    [pscustomobject]@{ Build = [IO.Path]::GetFileNameWithoutExtension($_); Version = $m.version; Branch = $m.branch; Built = $m.built_at }
  } | Sort-Object Built | Select-Object -Last 6 | Format-Table -AutoSize
  exit 0
}
if ($Build -notmatch '^v\d+-[0-9a-f]{7}$') { throw "Build must look like v103-ca4543e, got '$Build'" }

$Dir = Join-Path $env:TEMP 'stackchan-flash'
New-Item -ItemType Directory -Force $Dir | Out-Null
$Bin = Join-Path $Dir "$Build-app.bin"
$meta = git -C $Repo show "${Ref}:builds/$Build.json" | ConvertFrom-Json
if (-not $meta) { throw "builds/$Build.json not found on firmware-builds" }
# cmd redirection keeps the bytes intact (PowerShell 5.1 '>' would re-encode the binary)
cmd /c "git -C `"$Repo`" show ${Ref}:builds/$Build-app.bin > `"$Bin`""
if ($LASTEXITCODE -ne 0) { throw "builds/$Build-app.bin not found on firmware-builds" }

$size = (Get-Item $Bin).Length
$md5 = (Get-FileHash -Algorithm MD5 $Bin).Hash.ToLower()
if ($meta.address -ne $AppAddress) { throw "JSON address is '$($meta.address)', only $AppAddress is allowed" }
if ($size -ne [int64]$meta.size) { throw "size mismatch: file $size, JSON $($meta.size)" }
if ($md5 -ne $meta.md5.ToLower()) { throw "MD5 mismatch: file $md5, JSON $($meta.md5)" }
Write-Host "OK $Build ($($meta.version), branch $($meta.branch)): $size bytes, MD5 $md5, address $AppAddress"
}

if ($DryRun) { Write-Host 'DryRun: nothing flashed.'; exit 0 }

py -c "import esptool" 2>$null
if ($LASTEXITCODE -ne 0) { throw 'esptool missing: run  py -m pip install esptool' }

Write-Host "Flashing $Build to $Port at $AppAddress (no erase) ..."
py -m esptool --chip esp32s3 --port $Port --baud $Baud --before default-reset --after hard-reset `
  write-flash --flash-mode keep --flash-freq keep --flash-size keep $AppAddress $Bin
if ($LASTEXITCODE -ne 0) { throw "esptool failed (exit $LASTEXITCODE); robot keeps its old app if the write did not finish, otherwise flash again or use Command Hub" }

Write-Host "Flashed. Reading boot log for $BootSeconds s ..."
Start-Sleep -Seconds 2
& (Join-Path $PSScriptRoot 'robot-log.ps1') capture -Port $Port -Seconds $BootSeconds -Filtered
$log = Get-ChildItem (Join-Path $env:TEMP 'stackchan-logs') -File | Sort-Object LastWriteTime | Select-Object -Last 1
if ($log -and (Select-String -Path $log.FullName -SimpleMatch $meta.version -Quiet)) {
  Write-Host "VERIFIED: boot log shows $($meta.version) ($($log.FullName))"
} else {
  Write-Host "WARNING: $($meta.version) not seen in the boot log ($($log.FullName)); check GET /api/status"
}
