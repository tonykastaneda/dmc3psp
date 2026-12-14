[CmdletBinding()]
param(
    [switch]$SkipEboot   # reuse build\installer\EBOOT_publish.PBP (the last published build)
)

# Builds build\installer\dmc3psp-installer.exe (docs/INSTALLER.md): one file with Python inside, the generators
# (tools/*.py they need), the published data-free EBOOT (build_testroom.ps1 -Publish), ffmpeg, the menu font and the
# owner's own art. None of the game's data: tools/check_data_free.py --scan looks through the unpacked bundle.

$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Out = Join-Path $Root "build\installer"
$Venv = Join-Path $Out "venv"
$Py = Join-Path $Venv "Scripts\python.exe"

function Write-Log([string]$Message) {
    $line = "[{0}] {1}" -f (Get-Date).ToString("yyyy-MM-dd HH:mm:ss.fff zzz"), $Message
    Add-Content -LiteralPath (Join-Path $Root "TIME.txt") -Value $line -Encoding utf8
    Write-Host $line
}

function Invoke-Native([string]$File, [string[]]$Arguments) {
    & $File @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$File failed with exit code $LASTEXITCODE" }
}

New-Item -ItemType Directory -Force -Path $Out | Out-Null

# Python for the bundle: its own venv, so the installer carries known versions.
if (-not (Test-Path -LiteralPath $Py)) {
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @("-m", "venv", $Venv)
}
Invoke-Native $Py @("-m", "pip", "install", "--quiet", "--disable-pip-version-check", "pyinstaller==6.22.3", "pillow==13.0.0",
    "numpy==2.5.4", "imageio-ffmpeg==0.8.2")
$Ffmpeg = (& $Py -c "import imageio_ffmpeg; print(imageio_ffmpeg.get_ffmpeg_exe())").Trim()

# The EBOOT to ship: data-free, built with -Publish (no XMB pictures: the installer adds them). The build is then run
# again without -Publish, so build\testroom keeps its usual EBOOT for testing.
$Published = Join-Path $Out "EBOOT_publish.PBP"
if (-not $SkipEboot -or -not (Test-Path -LiteralPath $Published)) {
    & (Join-Path $PSScriptRoot "build_testroom.ps1") -Publish
    Copy-Item -LiteralPath (Join-Path $Root "build\testroom\EBOOT.PBP") -Destination $Published -Force
    & (Join-Path $PSScriptRoot "build_testroom.ps1")
}

Invoke-Native $Py @((Join-Path $Root "tools\installer\build_payload.py"), "--eboot", $Published, "--ffmpeg", $Ffmpeg, "--out", $Out)
$Bundle = Get-Content -LiteralPath (Join-Path $Out "bundle.json") -Raw | ConvertFrom-Json
$PyiArgs = @("-m", "PyInstaller", "--noconfirm", "--clean", "--onefile", "--windowed", "--name", "dmc3psp-installer",
    "--distpath", $Out, "--workpath", (Join-Path $Out "pyi"), "--specpath", (Join-Path $Out "pyi"),
    "--paths", (Join-Path $Root "tools\installer"), "--log-level", "WARN")
foreach ($pair in $Bundle.data) { $PyiArgs += @("--add-data", "$($pair[0]);$($pair[1])") }
foreach ($module in $Bundle.hidden) { $PyiArgs += @("--hidden-import", $module) }
$PyiArgs += (Join-Path $Root "tools\installer\dmc3_installer.py")
Invoke-Native $Py $PyiArgs
$Exe = Join-Path $Out "dmc3psp-installer.exe"

# None of the game's data in it: every bundled file (and module) against the packs' data and the disc's signatures.
$Unpacked = Join-Path $Out "unpacked"
Invoke-Native $Py @((Join-Path $Root "tools\installer\unpack_bundle.py"), $Exe, "--out", $Unpacked)
$Check = @((Join-Path $Root "tools\check_data_free.py"), "--build", (Join-Path $Root "build\testroom"),
    "--packs", (Join-Path $Root "tools\build_testroom.ps1"), "--scan", $Unpacked)
foreach ($art in $Bundle.art) { $Check += @("--owner-art", (Split-Path -Leaf $art)) }
Invoke-Native (Get-Command python -ErrorAction Stop).Source $Check
Write-Log ("Installer build completed: {0} ({1:N0} bytes)" -f $Exe, (Get-Item -LiteralPath $Exe).Length)
