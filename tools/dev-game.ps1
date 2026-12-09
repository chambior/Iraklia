<#
.SYNOPSIS
  Lance un prototype jouable en local : serveur + 4 robots + client graphique.

.DESCRIPTION
  Lancer : powershell -ExecutionPolicy Bypass -File tools\dev-game.ps1 (contourne la politique
  d'exécution pour cette seule commande). Prérequis : serveur installé (server\.venv) et client compilé (build\bin\Release\iraklia-client.exe),
  voir README. Dans le client : laissez « Salle » tel quel, entrez un nom, puis « Rejoindre ».
  Fermez la fenêtre du client pour tout arrêter.
#>
param(
    [int]$Port = 39039,
    [string]$Room = "salle",
    [double]$BotDelay = 0.6,
    [int]$Bots = 4
)
$root = Split-Path -Parent $PSScriptRoot
$python = Join-Path $root "server\.venv\Scripts\python.exe"
$client = Join-Path $root "build\bin\Release\iraklia-client.exe"
foreach ($f in @($python, $client)) {
    if (-not (Test-Path $f)) { Write-Error "introuvable : $f (voir README)"; exit 1 }
}

$started = @()
try {
    $started += Start-Process $python -ArgumentList "-m", "iraklia.server", "--port", $Port `
        -WorkingDirectory (Join-Path $root "server") -PassThru -WindowStyle Hidden
    Start-Sleep 1.5
    $started += Start-Process $python -ArgumentList "-m", "iraklia.bot", "--url", "ws://127.0.0.1:$Port", `
        "--room", $Room, "--count", $Bots, "--delay", $BotDelay `
        -WorkingDirectory (Join-Path $root "server") -PassThru -WindowStyle Hidden
    Write-Host "Serveur sur ws://127.0.0.1:$Port, $Bots robots dans le salon '$Room'."
    Write-Host "Dans le client : Serveur = ws://127.0.0.1:$Port, Salon = $Room, un nom, puis Rejoindre."
    $ui = Start-Process $client -PassThru
    $ui.WaitForExit()
}
finally {
    foreach ($p in $started) { if ($p -and -not $p.HasExited) { Stop-Process -Id $p.Id -ErrorAction SilentlyContinue } }
}
