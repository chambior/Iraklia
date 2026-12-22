<#
Installs, updates over and uninstalls silently, to check the installer (release CI, on a throwaway machine):

    tools/check_installer.ps1 -Setup dist/Iraklia-1.2.0-windows-x64-setup.exe -Version 1.2.0
#>
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$Version)
$ErrorActionPreference = "Stop"
$key = "HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{6F0E3B52-7C1D-4E0B-9B43-1A5C0D7E2F61}_is1"
if (Test-Path $key) { throw "Iraklia is already installed here: this check would remove it" }

function Install([string]$dir) {
    $p = Start-Process (Resolve-Path $Setup) -ArgumentList "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", $(if ($dir) { "/DIR=`"$dir`"" }) -Wait -PassThru
    if ($p.ExitCode -ne 0) { throw "installer: exit code $($p.ExitCode)" }
}
function Uninstall([string]$dir) {
    $p = Start-Process "$dir\unins000.exe" -ArgumentList "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" -Wait -PassThru
    if ($p.ExitCode -ne 0) { throw "uninstaller: exit code $($p.ExitCode)" }
    for ($i = 0; $i -lt 40 -and (Test-Path "$dir\unins000.exe"); $i++) { Start-Sleep -Milliseconds 250 }  # it ends in a copy of itself
}

$settings = "$env:APPDATA\Iraklia"
New-Item -ItemType Directory -Force $settings | Out-Null
Set-Content "$settings\check.txt" "player"

foreach ($dir in "$env:ProgramFiles\Iraklia", "$env:TEMP\Elsewhere\Iraklia") {
    Install $(if ($dir -like "$env:ProgramFiles*") { "" } else { $dir })
    if ((& "$dir\iraklia-client.exe" --version) -ne $Version) { throw "wrong version in $dir" }
    if ((Get-ItemProperty $key).DisplayVersion -ne $Version) { throw "wrong version in the installed programs" }

    # As after an update made without the installer: a file it does not know, in the list; and one of the player's.
    New-Item -ItemType Directory "$dir\assets\later" | Out-Null
    Set-Content "$dir\assets\later\new.txt" "new"
    Add-Content "$dir\iraklia-files.txt" "$('0' * 64)  assets/later/new.txt"
    Set-Content "$dir\mine.txt" "player"
    Install $dir  # over it: files of the previous version removed
    if (Test-Path "$dir\assets\later") { throw "file of the previous version left" }
    if ((& "$dir\iraklia-client.exe" --version) -ne $Version) { throw "wrong version after installing again" }

    Uninstall $dir
    $left = Get-ChildItem -Recurse -File $dir -ErrorAction SilentlyContinue | ForEach-Object Name
    if ("$left" -ne "mine.txt") { throw "left in ${dir}: $left" }
    Remove-Item -Recurse $dir
    if (Test-Path $key) { throw "still in the installed programs" }
}
if (-not (Test-Path "$settings\check.txt")) { throw "the settings must stay unless the player asks" }
Remove-Item "$settings\check.txt"
"Installer: ok"
