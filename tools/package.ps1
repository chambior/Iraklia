<#
Makes the Windows client zip, dist\Iraklia-<version>-windows-x64.zip, and with -Installer the installer,
dist\Iraklia-<version>-windows-x64-setup.exe (Inno Setup 6.3, tools\installer.iss).

    powershell -ExecutionPolicy Bypass -File tools\package.ps1 [-Version 1.2.3] [-BuildDir build] [-Installer]

Build the client first (BUILDING.md). The same script is used locally and by the release CI
(.github/workflows/release.yml), which passes the tag's version.

Contents: the game, the updater (iraklia-update.exe), the game files tracked by git (client/assets: art, fonts, sounds, quotes),
README.txt (client/README-release.txt with the version filled in) CHANGELOG.md and the file list used by updates (iraklia-files.txt). If the executable was
built with the dynamic Visual C++ runtime (/MD), the runtime DLLs are added.
#>
param(
    [string]$Version = "",
    [string]$BuildDir = "build",
    [string]$OutDir = "dist",
    [switch]$Installer,
    [switch]$TestBuild  # accepts a build made with -DIRAKLIA_UPDATE_TEST=ON (never published)
)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo

if (-not $Version) {
    $Version = (git describe --tags --always --dirty 2>$null)
    if ($Version -notmatch '^v?\d+\.\d+\.\d+') { $Version = "0.0.0-dev" }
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
$updater = Join-Path (Split-Path -Parent $exe) "iraklia-update.exe"
if (-not (Test-Path $updater)) { throw "No $updater" }
Copy-Item $updater $stage
# A test build looks for updates on this computer: it must never be published.
foreach ($f in $exe, $updater) {
    $test = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes((Resolve-Path $f))).Contains("IRAKLIA_UPDATE_API")
    if ($test -ne [bool]$TestBuild) { throw "$f : update test build = $test, expected $([bool]$TestBuild) (IRAKLIA_UPDATE_TEST)" }
}
# The version shown by the game is the package's (1.1.1 and 1.1.2 said "Version 1").
$shown = (& $exe --version | Out-String).Trim()
if ($shown -ne $Version -and $shown -ne "dev") { throw "The executable says version '$shown', not '$Version'" }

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

python tools/make_manifest.py $stage $Version
if ($LASTEXITCODE -ne 0) { throw "make_manifest.py failed" }

$zip = Join-Path $OutDir "$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path $stage -DestinationPath $zip
$size = [math]::Round((Get-Item $zip).Length / 1MB, 1)
Write-Output "$zip ($size MB)"

if ($Installer) {
    $iscc = @("iscc", "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe") | Where-Object { Get-Command $_ -ErrorAction SilentlyContinue } | Select-Object -First 1
    if (-not $iscc) { throw "Inno Setup not found (https://jrsoftware.org/isdl.php)" }
    & $iscc /Qp "/DVersion=$Version" "/DStage=$((Resolve-Path $stage).Path)" "/DOutput=$((Resolve-Path $OutDir).Path)" "/DIcon=$repo\client\assets\icon\iraklia.ico" tools\installer.iss
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed" }
    Write-Output (Join-Path $OutDir "$name-setup.exe")
}
