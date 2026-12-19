# Builds the arcade launcher and writes it to app slot ota_1 (0x420000).
param([string]$Port = "COM12")
. C:\Espressif\tools\Microsoft.v5.5.7.PowerShell_profile.ps1 *> $null
Set-Location $PSScriptRoot
idf.py build
if ($LASTEXITCODE -ne 0) { exit 1 }
python -m esptool --chip esp32p4 -p $Port -b 921600 write_flash 0x420000 build\arcade_p4.bin
