<#
Makes the Windows client zip: dist\Iraklia-<version>-windows-x64.zip

    powershell -ExecutionPolicy Bypass -File tools\package.ps1 [-Version 1.2.3] [-BuildDir build]

Build the client first (BUILDING.md). The same script is used locally and by the release CI
(.github/workflows/release.yml), which passes the tag's version.

Zip contents: the executable, the game files tracked by git (client/assets: art, fonts, sounds, quotes),
README.txt (client/README-release.txt with the version filled in) and CHANGELOG.md. If the executable was
built with the dynamic Visual C++ runtime (/MD), the runtime DLLs are added.
#>
param(
    [string]$Version = "",
    [string]$BuildDir = "build",
    [string]$OutDir = "dist"
)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo

if (-not $Version) {
    $Version = (git describe --tags --always --dirty 2>$null)
    if (-not $Version) { $Version = "dev" }
    $Version = $Version -replace '^v', ''
}

# Visual Studio (multi-config): bin\Release; Ninja: bin
$exe = @("$BuildDir\bin\Release\iraklia-client.exe", "$BuildDir\bin\iraklia-client.exe") |
    Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $exe) { throw "No executable in $BuildDir\bin: build the client first (BUILDING.md)." }

$name = "Iraklia-$Version-windows-x64"
$stage = Join-Path $OutDir $name
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null

Copy-Item $exe (Join-Path $stage "iraklia-client.exe")

# Game files: only those tracked by git (no contact sheet, no work files)
$files = git ls-files -- client/assets
if (-not $files) { throw "git ls-files client/assets returned nothing" }
foreach ($f in $files) {
    $dest = Join-Path $stage ("assets/" + $f.Substring("client/assets/".Length))
    New-Item -ItemType Directory -Force (Split-Path -Parent $dest) | Out-Null
    Copy-Item -LiteralPath $f $dest
}

$readme = [IO.File]::ReadAllText((Join-Path $repo "client/README-release.txt"), [Text.Encoding]::UTF8)
[IO.File]::WriteAllText((Join-Path $stage "README.txt"), $readme.Replace("{{VERSION}}", $Version), (New-Object Text.UTF8Encoding $true))
Copy-Item CHANGELOG.md $stage

# Visual C++ runtime: not needed when the client is linked statically (client/CMakeLists.txt)
$bytes = [IO.File]::ReadAllBytes((Resolve-Path $exe))
if ([Text.Encoding]::ASCII.GetString($bytes).IndexOf("VCRUNTIME140.dll", [StringComparison]::OrdinalIgnoreCase) -ge 0) {
    Write-Warning "Executable uses the dynamic runtime: adding the Visual C++ DLLs (reconfigure the build to avoid them)."
    foreach ($dll in "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll") {
        Copy-Item (Join-Path $env:SystemRoot "System32\$dll") $stage
    }
}

$zip = Join-Path $OutDir "$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path $stage -DestinationPath $zip
$size = [math]::Round((Get-Item $zip).Length / 1MB, 1)
Write-Output "$zip ($size MB)"
