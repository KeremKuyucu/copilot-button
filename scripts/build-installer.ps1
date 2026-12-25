# CopilotButton.exe dosyasindan CopilotButtonSetup.exe olusturur (Inno Setup 6.3+).
# -Optional: Inno Setup kurulu degilse hata vermeden atlar.
param([switch]$Optional)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

$iscc = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source
if (-not $iscc) {
    $iscc = Get-ChildItem -ErrorAction SilentlyContinue -Path @(
        "${env:ProgramFiles(x86)}\Inno Setup *\ISCC.exe"
        "$env:ProgramFiles\Inno Setup *\ISCC.exe"
        "$env:LOCALAPPDATA\Programs\Inno Setup *\ISCC.exe"
    ) | Select-Object -First 1 -ExpandProperty FullName
}

if (-not $iscc) {
    $msg = 'Inno Setup bulunamadi, yukleyici olusturulmadi. Kurulum: winget install JRSoftware.InnoSetup'
    if ($Optional) { Write-Host "[BILGI] $msg"; exit 0 }
    Write-Host "[HATA] $msg"
    exit 1
}

& $iscc /Qp "$root\installer\CopilotButton.iss"
exit $LASTEXITCODE
