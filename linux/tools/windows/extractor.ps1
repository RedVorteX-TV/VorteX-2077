# VorteX 2077 - extractor de Cyberpunk 2077 (macOS, GOG) para Windows.
# Lo lanza "EXTRAER-CYBERPUNK.bat". Pregunta dónde está la descarga de GOG y dónde extraer el juego, consigue Python
# si el equipo no lo tiene (una copia portátil junto a este script: no se instala nada en el sistema) y deja una
# carpeta Cyberpunk2077 lista para copiar a la consola.

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Console]::OutputEncoding = [Text.Encoding]::UTF8
$env:PYTHONIOENCODING = 'utf-8'
$env:PYTHONUTF8 = '1'
Add-Type -AssemblyName System.Windows.Forms
[Windows.Forms.Application]::EnableVisualStyles()

$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
$Tool = Join-Path $Here 'gog_mac_extract.py'
$Title = 'VorteX 2077 - Extraer Cyberpunk 2077'
$PyVersion = '3.12.10'

function Say($text, $color = 'Gray') { Write-Host $text -ForegroundColor $color }

function Show-Box($text, $icon = 'Information', $buttons = 'OK') {
    return [Windows.Forms.MessageBox]::Show($text, $Title, $buttons, $icon)
}

function Fail($text) {
    Say ''
    Say "ERROR: $text" 'Red'
    [void](Show-Box $text 'Error')
    exit 1
}

function Pick-Folder($description, $start) {
    $dlg = New-Object Windows.Forms.FolderBrowserDialog
    $dlg.Description = $description
    $dlg.ShowNewFolderButton = $true
    if ($start -and (Test-Path $start)) { $dlg.SelectedPath = $start }
    $owner = New-Object Windows.Forms.Form -Property @{ TopMost = $true }
    $res = $dlg.ShowDialog($owner)
    $owner.Dispose()
    if ($res -ne [Windows.Forms.DialogResult]::OK) { return $null }
    return $dlg.SelectedPath
}

function Gib($bytes) { return '{0:N1} GB' -f ($bytes / 1GB) }

# --- Python ----------------------------------------------------------------------------------------------------------
function Test-Python($exe, [string[]]$pre = @()) {
    try {
        $out = & $exe @pre -c 'import sys,zlib,lzma,bz2;print(sys.version_info[0]*100+sys.version_info[1])' 2>$null
        if ($LASTEXITCODE -eq 0 -and [int]$out -ge 308) { return $true }
    } catch { }
    return $false
}

function Get-Python {
    $portable = Join-Path $Here '_python\python.exe'
    if (Test-Path $portable) { if (Test-Python $portable) { return ,@($portable) } }
    if (Get-Command py -ErrorAction SilentlyContinue) { if (Test-Python 'py' @('-3')) { return ,@('py', '-3') } }
    $sys = Get-Command python -ErrorAction SilentlyContinue
    # "python" may be the Microsoft Store shortcut, which only opens the Store: Test-Python rules it out.
    if ($sys -and $sys.Source -notlike '*WindowsApps*') { if (Test-Python $sys.Source) { return ,@($sys.Source) } }

    Say 'No hay Python en este equipo: descargando una copia portátil (unos 10 MB, no se instala nada)...' 'Yellow'
    $arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'amd64' }
    $url = "https://www.python.org/ftp/python/$PyVersion/python-$PyVersion-embed-$arch.zip"
    $zip = Join-Path $env:TEMP "python-$PyVersion-embed-$arch.zip"
    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
        $dir = Join-Path $Here '_python'
        if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
        Expand-Archive -Path $zip -DestinationPath $dir -Force
        Remove-Item $zip -Force
    } catch {
        Fail "No se ha podido descargar Python desde python.org.`n`nComprueba la conexión a Internet o instala Python desde https://www.python.org y vuelve a abrir este programa.`n`n($($_.Exception.Message))"
    }
    if (-not (Test-Python $portable)) { Fail 'La copia portátil de Python no funciona en este equipo.' }
    Say 'Python listo.' 'Green'
    return ,@($portable)
}

# --- Main ------------------------------------------------------------------------------------------------------------
Clear-Host
Say '==========================================================' 'Cyan'
Say '   VorteX 2077 - Extraer Cyberpunk 2077 (versión Mac)' 'Cyan'
Say '==========================================================' 'Cyan'
Say ''
Say 'Necesitas la versión de macOS 2.5 de GOG ya descargada: los archivos .pkg'
Say '(juego, y si quieres Phantom Liberty y los parches de idioma) y los GameData_*.'
Say ''

if (-not (Test-Path $Tool)) { Fail "Falta gog_mac_extract.py junto a este programa ($Here)." }

# 1. Download folder
$src = $null
while (-not $src) {
    Say '1) Elige la carpeta donde descargaste el juego de GOG...' 'White'
    $src = Pick-Folder 'Paso 1 de 2: carpeta con la descarga de GOG (los .pkg y los GameData_*)' "$env:USERPROFILE\Downloads"
    if (-not $src) { Say 'Cancelado.'; exit 1 }
    $pkgs = @(Get-ChildItem -LiteralPath $src -Filter '*.pkg' -File)
    $base = @($pkgs | Where-Object { $_.Name -match '^cyberpunk_2077_.*macos.*\.pkg$' -and $_.Name -notmatch 'language' })
    if ($base.Count -eq 0) {
        [void](Show-Box "En esa carpeta no está el instalador del juego (cyberpunk_2077_..._macOS_....pkg).`n`nElige la carpeta donde descargaste los archivos de GOG." 'Warning')
        $src = $null
    }
}
$all = @(Get-ChildItem -LiteralPath $src -File | Where-Object { $_.Name -like '*.pkg' -or $_.Name -like 'GameData_*' })
$total = ($all | Measure-Object Length -Sum).Sum
Say "   $src" 'Gray'
foreach ($p in $pkgs) { Say ("   - {0}  ({1})" -f $p.Name, (Gib $p.Length)) 'Gray' }
# What will be installed, in the order it is applied: game, Phantom Liberty, then every language patch found.
$hasPL = [bool]($pkgs | Where-Object { $_.Name -like 'dlc_*phantom*' })
$langs = @($pkgs | Where-Object { $_.Name -match 'language_patch' })
Say ''
Say '   Se instalará:' 'White'
Say '   + Juego base' 'Green'
if ($hasPL) { Say '   + Phantom Liberty' 'Green' }
foreach ($l in $langs) {
    $bare = $l.Name -replace 'phantom_liberty_', ''
    $lang = if ($bare -match '_([a-z]+(?:_[a-z]+)?)_language_patch') { $Matches[1] -replace '_', ' ' } else { $l.Name }
    $what = if ($l.Name -match 'phantom') { "Parche de idioma de Phantom Liberty: $lang" } else { "Parche de idioma: $lang" }
    if ($l.Name -match 'phantom' -and -not $hasPL) {
        Say "   ! $what (no está Phantom Liberty: no tendrá efecto)" 'Yellow'
    } else {
        Say "   + $what" 'Green'
    }
}
if ($langs.Count -eq 0) { Say '   (Sin parches de idioma: el juego tendrá voces en inglés y textos en todos los idiomas)' 'Yellow' }
Say ("   - {0} archivos GameData_*" -f @($all | Where-Object { $_.Name -like 'GameData_*' }).Count) 'Gray'
Say ("   Total descarga: {0}" -f (Gib $total)) 'Gray'
if (-not ($pkgs | Where-Object { $_.Name -like 'dlc_*phantom*' })) {
    Say '   (No está Phantom Liberty: se extraerá solo el juego base)' 'Yellow'
}
Say ''

# 2. Destination
$dest = $null
while (-not $dest) {
    Say '2) Elige dónde extraer el juego (se creará una carpeta Cyberpunk2077 dentro)...' 'White'
    $parent = Pick-Folder 'Paso 2 de 2: dónde extraer el juego (se creará la carpeta Cyberpunk2077 dentro). Hacen falta unos 120 GB libres.' (Split-Path $src -Qualifier)
    if (-not $parent) { Say 'Cancelado.'; exit 1 }
    $dest = Join-Path $parent 'Cyberpunk2077'
    $need = [int64]($total * 1.02)
    $drive = $null
    try { $drive = New-Object IO.DriveInfo((Split-Path $parent -Qualifier)) } catch { }
    if ($drive -and $drive.AvailableFreeSpace -lt $need) {
        [void](Show-Box ("No hay espacio suficiente en {0}.`n`nLibre: {1}`nNecesario: unos {2}`n`nElige otra unidad." -f $drive.Name, (Gib $drive.AvailableFreeSpace), (Gib $need)) 'Warning')
        $dest = $null
        continue
    }
    if ((Test-Path $dest) -and (Get-ChildItem -LiteralPath $dest -Force | Select-Object -First 1)) {
        $r = Show-Box "La carpeta $dest ya existe y no está vacía.`n`n¿Extraer encima de lo que hay?" 'Question' 'YesNo'
        if ($r -ne [Windows.Forms.DialogResult]::Yes) { $dest = $null }
    }
}
Say "   $dest" 'Gray'
Say ''

$r = Show-Box ("Se va a extraer el juego:`n`nDesde: {0}`nHacia: {1}`n`nTarda entre 30 minutos y más de una hora según el disco. No apagues ni suspendas el PC.`n`n¿Empezar?" -f $src, $dest) 'Question' 'YesNo'
if ($r -ne [Windows.Forms.DialogResult]::Yes) { Say 'Cancelado.'; exit 1 }

# 3. Python + extraction
$py = @(Get-Python)
# A path that ends in a backslash ("F:\") would escape the closing quote of the argument: "F:\." means the same.
$srcArg = if ($src.EndsWith('\')) { $src + '.' } else { $src }
$pyExe = $py[0]
$pyArgs = @()
if ($py.Count -gt 1) { $pyArgs = $py[1..($py.Count - 1)] }
Say ''
Say 'Extrayendo... (puedes minimizar esta ventana)' 'White'
$start = Get-Date
& $pyExe @pyArgs $Tool install $srcArg $dest
$code = $LASTEXITCODE
$mins = [int]((Get-Date) - $start).TotalMinutes

if ($code -ne 0) {
    Fail 'La extracción no se ha completado. Mira el mensaje de arriba en esta ventana.'
}
$exe = Join-Path $dest 'Cyberpunk2077.app\Contents\MacOS\Cyberpunk2077'
if (-not (Test-Path -LiteralPath $exe)) { Fail 'No se encuentra el ejecutable del juego en la carpeta extraída.' }
$size = (Get-ChildItem -LiteralPath $dest -Recurse -File | Where-Object { $_.FullName -notlike '*\_gog_support\*' } | Measure-Object Length -Sum).Sum
Say ''
Say '==========================================================' 'Green'
Say ("  LISTO en {0} min. Juego extraído: {1}" -f $mins, (Gib $size)) 'Green'
Say "  $dest" 'Green'
Say '==========================================================' 'Green'
Say ''
Say 'Copia esa carpeta entera a la consola (microSD o memoria interna).'
Say 'VorteX 2077 la busca solo al abrirlo, o te pide que la elijas.'
[void](Show-Box ("¡Listo! Juego extraído en:`n`n{0}`n({1})`n`nCopia esa carpeta a la consola: VorteX 2077 la`nbusca solo al abrirlo, o te pide que la elijas." -f $dest, (Gib $size)))
exit 0
