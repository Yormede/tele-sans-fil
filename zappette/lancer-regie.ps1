# Lance la régie en arrière-plan, sans fenêtre, indépendante du programme qui l'a démarrée.
# Ne fait rien si elle tourne déjà. Ne s'installe nulle part et ne démarre pas avec Windows.
$ErrorActionPreference = 'Stop'
$dossier = Join-Path $PSScriptRoot 'regie'
$config = Get-Content (Join-Path $dossier 'config.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$port = if ($config.port) { $config.port } else { 8790 }
$deja = Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
if ($deja) { "Le port $port est pris par le processus $($deja.OwningProcess) : elle tourne sans doute deja."; exit 0 }
$node = (Get-Command node.exe).Source
Push-Location $dossier
try { & npm.cmd run --silent build; if ($LASTEXITCODE) { throw 'La page ne se compile pas.' } } finally { Pop-Location }
# Par WMI, le processus n'est pas l'enfant de cette fenetre : la fermer ne l'arrete pas.
$ligne = 'cmd.exe /d /s /c ""{0}" src/serveur/main.ts > journal.txt 2>&1"' -f $node
$cache = New-CimInstance -ClassName Win32_ProcessStartup -ClientOnly -Property @{ ShowWindow = [uint16]0 }
$r = Invoke-CimMethod -ClassName Win32_Process -MethodName Create -Arguments @{ CommandLine = $ligne; CurrentDirectory = $dossier; ProcessStartupInformation = $cache }
if ($r.ReturnValue) { throw "Lancement impossible (code $($r.ReturnValue))." }
for ($i = 0; $i -lt 40; $i++) {
  $l = Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
  if ($l) { "Regie lancee, processus $($l.OwningProcess), port $port."; exit 0 }
  Start-Sleep -Milliseconds 250
}
Get-Content (Join-Path $dossier 'journal.txt') -ErrorAction SilentlyContinue
throw 'La regie n''a pas demarre.'
