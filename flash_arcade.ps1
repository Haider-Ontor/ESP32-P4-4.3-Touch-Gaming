# Builds the arcade launcher and writes it to app slot ota_1 (0x420000).
# Before writing, the NVS partition (settings + save games) is backed up to backups\.
# Only the app slot is written: saves, the other app slot and the bootloader are untouched.
param([string]$Port = "COM12", [switch]$NoBuild)
. C:\Espressif\tools\Microsoft.v5.5.7.PowerShell_profile.ps1 *> $null
Set-Location $PSScriptRoot
if (-not $NoBuild) {
    idf.py build
    if ($LASTEXITCODE -ne 0) { exit 1 }
}
New-Item -ItemType Directory -Force backups | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
python -m esptool --chip esp32p4 -p $Port -b 921600 read_flash 0x9000 0x6000 "backups\nvs-$stamp.bin"
if ($LASTEXITCODE -ne 0) { Write-Host "NVS backup failed - not flashing."; exit 1 }
Write-Host "Saved NVS backup: backups\nvs-$stamp.bin"
python -m esptool --chip esp32p4 -p $Port -b 921600 write_flash 0x420000 build\arcade_p4.bin
