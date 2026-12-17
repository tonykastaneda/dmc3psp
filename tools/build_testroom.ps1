[CmdletBinding()]
param(
    [switch]$Regenerate,
    [switch]$HeapStat,  # tests: heapstat.c counts the heap by call site (HEAPSTAT.TXT); not for release
    [switch]$Publish    # an EBOOT to publish: no XMB pictures (they're made from the player's files; the installer adds them)
)

# Builds build\testroom\EBOOT.PBP: the sceGu test room (Dante + grey floor +
# white grid). Uses the full PSPSDK under .tools\pspdev (crt0, newlib, libpspgu)
# rather than the freestanding bootstrap path in build_psp.ps1.

$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Build = Join-Path $Root "build\testroom"
$Objects = Join-Path $Build "obj"
$Generated = Join-Path $Build "generated"
$CrossBin = Join-Path $Root ".tools\pspdev\bin"
$SDK = Join-Path $Root ".tools\pspdev\psp\sdk"
$Source = Join-Path $Root "psp\testroom"

function Write-Log([string]$Message) {
    $line = "[{0}] {1}" -f (Get-Date).ToString("yyyy-MM-dd HH:mm:ss.fff zzz"), $Message
    Add-Content -LiteralPath (Join-Path $Root "TIME.txt") -Value $line -Encoding utf8
    Write-Host $line
}

function Invoke-Native([string]$File, [string[]]$Arguments) {
    & $File @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$File failed with exit code $LASTEXITCODE" }
}

if (-not (Test-Path -LiteralPath (Join-Path $CrossBin "psp-gcc.exe"))) {
    throw "Repo-local PSP toolchain is missing under .tools\pspdev"
}
$env:PATH = "$CrossBin;$env:PATH"
New-Item -ItemType Directory -Force -Path $Build, $Objects, $Generated | Out-Null

# DO NOT REMOVE: the owner's credit must be intact and on the Options screen, or the build stops (CLAUDE.md / AGENTS.md).
Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\check_credit.py"))

$Header = Join-Path $Generated "model_runtime.h"
$EnemyAiHeader = Join-Path $Generated "enemy_ai_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $Header) -or -not (Test-Path -LiteralPath $EnemyAiHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root 'tools\gen_enemy_ai.py')).LastWriteTime -gt (Get-Item -LiteralPath $EnemyAiHeader).LastWriteTime -or
    (Get-Item -LiteralPath (Join-Path $Root 'tools\prepare_skinned_model.py')).LastWriteTime -gt (Get-Item -LiteralPath $Header).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    if (-not $Iso) { throw "The source ISO is required to generate the Dante model data" }
    $Python = (Get-Command python -ErrorAction Stop).Source
    Invoke-Native $Python @((Join-Path $Root "tools\prepare_skinned_model.py"), $Iso.FullName, "--output", $Generated)
}

$StageBin = Join-Path $Build "STAGE.BIN"
if ($Regenerate -or -not (Test-Path -LiteralPath $StageBin)) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    $Python = (Get-Command python -ErrorAction Stop).Source
    Invoke-Native $Python @((Join-Path $Root "tools\prepare_stage.py"), $Iso.FullName, "--output", $StageBin)
}

$StageM1 = Join-Path $Build "STAGE_M1.BIN"
if ($Regenerate -or -not (Test-Path -LiteralPath $StageM1)) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    $Python = (Get-Command python -ErrorAction Stop).Source
    Invoke-Native $Python @((Join-Path $Root "tools\prepare_stage.py"), $Iso.FullName, "--output", $StageM1, "--slot", "272")
}

if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Generated "rooms_runtime.h")) -or
    -not (Test-Path -LiteralPath (Join-Path $Generated "bloody_palace_runtime.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\gen_rooms.py")).LastWriteTime -gt
    (Get-Item -LiteralPath (Join-Path $Generated "rooms_runtime.h")).LastWriteTime -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\gimmicks.py")).LastWriteTime -gt
    (Get-Item -LiteralPath (Join-Path $Generated "rooms_runtime.h")).LastWriteTime -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_stage.py")).LastWriteTime -gt
    (Get-Item -LiteralPath (Join-Path $Generated "rooms_runtime.h")).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    $Python = (Get-Command python -ErrorAction Stop).Source
    Invoke-Native $Python @((Join-Path $Root "tools\gen_rooms.py"), $Iso.FullName, "--output", $Build, "--header", (Join-Path $Generated "rooms_runtime.h"))
}

# Leviathan's tunnel walls are EFM STAY meshes, unlike earlier static stages.
$Python = (Get-Command python -ErrorAction Stop).Source
$Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
foreach ($M8Room in 300..313) {
    $M8Bin = Join-Path $Build ("ROOM_{0}.BIN" -f $M8Room)
    $M8Sources = @("tools\prepare_stage.py", "tools\gimmicks.py")
    $M8Stale = -not (Test-Path -LiteralPath $M8Bin)
    foreach ($M8Source in $M8Sources) {
        if (-not $M8Stale -and (Get-Item (Join-Path $Root $M8Source)).LastWriteTime -gt (Get-Item $M8Bin).LastWriteTime) { $M8Stale = $true }
    }
    if ($Regenerate -or $M8Stale) {
        Invoke-Native $Python @((Join-Path $Root "tools\prepare_stage.py"), $Iso.FullName, "--output", $M8Bin, "--slot", [string](680 + 4 * ($M8Room - 300)))
    }
}

# M10 adds rigid motion tags to the existing bridge stages.
foreach ($M10Room in @(201,206)) {
    $M10Bin = Join-Path $Build ("ROOM_{0}.BIN" -f $M10Room)
    if ($Regenerate -or -not (Test-Path $M10Bin) -or
        (Get-Item (Join-Path $Root "tools\prepare_stage.py")).LastWriteTime -gt (Get-Item $M10Bin).LastWriteTime) {
        $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
        Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_stage.py"), $Iso.FullName, "--output", $M10Bin, "--slot", [string](512+4*($M10Room-200)))
    }
}

# Dante's script data (tools/gen_combat_data.py -> psp/testroom/combat_data.h, local): rebuilt when the script is newer.
$CombatData = Join-Path $Generated "combat_data.h"
if (-not (Test-Path -LiteralPath $CombatData) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\gen_combat_data.py")).LastWriteTime -gt (Get-Item -LiteralPath $CombatData).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Push-Location (Join-Path $Root "tools")
    try { Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\gen_combat_data.py"), "--iso", $Iso.FullName, "--out", $CombatData) } finally { Pop-Location }
}

# Dante's hit caps (tools/gen_dante_caps.py): GDATA 0 chunks 6 / 7.
if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Generated "dante_caps_runtime.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\gen_dante_caps.py")).LastWriteTime -gt (Get-Item -LiteralPath (Join-Path $Generated "dante_caps_runtime.h")).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\gen_dante_caps.py"), $Iso.FullName, "--out", (Join-Path $Generated "dante_caps_runtime.h"))
}

# Sound effects and motion events (tools/gen_sfx.py).
if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Build "SFX_W9.BIN")) -or -not (Test-Path -LiteralPath (Join-Path $Build "SFX_RESULT.BIN")) -or -not (Test-Path -LiteralPath (Join-Path $Build "SFX_EN00.BIN")) -or -not (Test-Path -LiteralPath (Join-Path $Generated "sfx_runtime.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\gen_sfx.py")).LastWriteTime -gt (Get-Item -LiteralPath (Join-Path $Generated "sfx_runtime.h")).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\gen_sfx.py"), $Iso.FullName, "--output", $Build, "--header", (Join-Path $Generated "sfx_runtime.h"))
}

# Each room's own effect pack (tools/prepare_room_fx.py): FXRM_<slot>.BIN beside the EBOOT, the game's effect bank 3.
$RoomFxHeader = Join-Path $Generated "room_fx_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $RoomFxHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_room_fx.py")).LastWriteTime -gt (Get-Item -LiteralPath $RoomFxHeader).LastWriteTime -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\native_fx.py")).LastWriteTime -gt (Get-Item -LiteralPath $RoomFxHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_room_fx.py"), $Iso.FullName, "--output", $Build, "--header", $RoomFxHeader)
}

# The game's unlocks: Mission Select's rows, costumes and gallery (tools/gen_unlocks.py).
$UnlockHeader = Join-Path $Generated "unlock_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $UnlockHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\gen_unlocks.py")).LastWriteTime -gt (Get-Item -LiteralPath $UnlockHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\gen_unlocks.py"), $Iso.FullName, "--header", $UnlockHeader)
}

# Mission Select's Gallery: its pictures (GALLERY.BIN beside the EBOOT) and tables (tools/prepare_gallery.py).
$GalleryHeader = Join-Path $Generated "gallery_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $GalleryHeader) -or -not (Test-Path -LiteralPath (Join-Path $Build "GALLERY.BIN")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_gallery.py")).LastWriteTime -gt (Get-Item -LiteralPath $GalleryHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_gallery.py"), $Iso.FullName, "--output", (Join-Path $Build "GALLERY.BIN"), "--header", $GalleryHeader)
}
# The costumes' packs (COSTUME_<pack>.BIN beside the EBOOT: body, textures, coat; tools/prepare_costumes.py).
$CostumeProbe = Join-Path $Build "COSTUME_10.BIN"
if ($Regenerate -or -not (Test-Path -LiteralPath $CostumeProbe) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_costumes.py")).LastWriteTime -gt (Get-Item -LiteralPath $CostumeProbe).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Push-Location (Join-Path $Root "tools")
    try { Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_costumes.py"), $Iso.FullName, "--output", $Build) } finally { Pop-Location }
}

# The crystals' and combo statues' models and effects (tools/prepare_set_models.py).
$SetModelsHeader = Join-Path $Generated "set_models_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $SetModelsHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_set_models.py")).LastWriteTime -gt (Get-Item -LiteralPath $SetModelsHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_set_models.py"), $Iso.FullName, "--output", $Generated, "--bins", $Build)
}

# The enemies' SHW shadow hulls (tools/gen_enemy_shadows.py).
$EnemyShadowHeader = Join-Path $Generated "enemy_shadow_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $EnemyShadowHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\gen_enemy_shadows.py")).LastWriteTime -gt (Get-Item -LiteralPath $EnemyShadowHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\gen_enemy_shadows.py"), $Iso.FullName, "--header", $EnemyShadowHeader)
}

# A seal's hand (tools/prepare_seal_hand.py).
if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Generated "seal_hand_runtime.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_seal_hand.py")).LastWriteTime -gt
    (Get-Item -LiteralPath (Join-Path $Generated "seal_hand_runtime.h")).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_seal_hand.py"), $Iso.FullName, "--output", $Generated)
}

# The Jester's bomb and hand (tools/prepare_jester_props.py).
if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Generated "jester_props_runtime.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_jester_props.py")).LastWriteTime -gt
    (Get-Item -LiteralPath (Join-Path $Generated "jester_props_runtime.h")).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_jester_props.py"), $Iso.FullName, "--output", $Generated)
}

# Lady's grapple hook and cable, including the cable's native skin weights.
if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Generated "lady_wire_runtime.h")) -or
    (Get-Item (Join-Path $Root "tools\prepare_lady_wire.py")).LastWriteTime -gt
    (Get-Item (Join-Path $Generated "lady_wire_runtime.h")).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_lady_wire.py"), $Iso.FullName, "--output", $Generated)
}

# The missions' music (tools/gen_music.py): the rooms' BGM table and BGM_nnn.BIN tracks.
if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Generated "music_runtime.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\gen_music.py")).LastWriteTime -gt (Get-Item -LiteralPath (Join-Path $Generated "music_runtime.h")).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\gen_music.py"), $Iso.FullName, "--output", $Build, "--header", (Join-Path $Generated "music_runtime.h"))
}

# The real-time cutscenes the missions play (psp/testroom/main.c mission_opening_demos, mission_clear_demos, room_demos;
# docs/CUTSCENES.md):
# DEMO_nnn.BIN and DSTG_nnn.BIN beside the EBOOT, baked once (a few minutes each).
foreach ($DemoId in @(5,123,9,16,25,27,31,36,39,41,43,46,49,51,55, 8,10,15,20,24,26,30,35,42,50,59,60, 6,7,12,13,22,23,28,29,32,33,44, 53, 56,45,48,17,47,52,57,58, 2, 34, 11, 114, 326, 37, 3, 220)) {   # 220: Vergil's, for Demo Digest
    $DemoBin = Join-Path $Build ("DEMO_{0:D3}.BIN" -f $DemoId)
    # Also when tools/prepare_demo.py is newer than it: an old one was kept before, so the build played stale cutscenes.
    if ($Regenerate -or -not (Test-Path $DemoBin) -or
        (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_demo.py")).LastWriteTime -gt (Get-Item -LiteralPath $DemoBin).LastWriteTime) {
        $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
        Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_demo.py"), $Iso.FullName, [string]$DemoId, "--output", $Build)
    }
    elseif (-not (Test-Path (Join-Path $Build ("DAUD_{0:D3}.BIN" -f $DemoId)))) {   # its sound
        $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
        Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_demo.py"), $Iso.FullName, [string]$DemoId, "--output", $Build, "--audio-only")
    }
}

if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Generated "gigapede_runtime.h"))) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    $Python = (Get-Command python -ErrorAction Stop).Source
    Invoke-Native $Python @((Join-Path $Root "tools\prepare_gigapede.py"), $Iso.FullName, "--output", (Join-Path $Generated "gigapede_runtime.h"))
}

$CerberusHeader = Join-Path $Generated "boss_cerberus_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $CerberusHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_cerberus.py")).LastWriteTime -gt (Get-Item -LiteralPath $CerberusHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_cerberus.py"), $Iso.FullName, "--output", $Generated)
}

$AgniHeader = Join-Path $Generated "agni_rudra_scripts.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $AgniHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_agni_rudra.py")).LastWriteTime -gt (Get-Item -LiteralPath $AgniHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_agni_rudra.py"), $Iso.FullName, "--output", $Generated)
}

$BeowulfHeader = Join-Path $Generated "beowulf_scripts.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $BeowulfHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_beowulf.py")).LastWriteTime -gt (Get-Item -LiteralPath $BeowulfHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_beowulf.py"), $Iso.FullName, "--output", $Generated)
}
$ArachneHeader = Join-Path $Generated "arachne_scripts.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $ArachneHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_arachne.py")).LastWriteTime -gt (Get-Item -LiteralPath $ArachneHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_arachne.py"), $Iso.FullName, "--output", $Generated)
}
$SoulHeader = Join-Path $Generated "soul_eater_scripts.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $SoulHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_soul_eater.py")).LastWriteTime -gt (Get-Item -LiteralPath $SoulHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_soul_eater.py"), $Iso.FullName, "--output", $Generated)
}

$VergilHeader = Join-Path $Generated "boss_vergil_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $VergilHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_vergil.py")).LastWriteTime -gt (Get-Item -LiteralPath $VergilHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_vergil.py"), $Iso.FullName, "--output", $Generated)
}

# Mission 19's partner, CPlVergil (tools/prepare_vergil_player.py): pl001's motions, scripts, commands, caps and records.
$VergilPlHeader = Join-Path $Generated "vergil_player_data.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $VergilPlHeader) -or -not (Test-Path -LiteralPath (Join-Path $Generated "boss_vergilpl_motions.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_vergil_player.py")).LastWriteTime -gt (Get-Item -LiteralPath $VergilPlHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_vergil_player.py"), $Iso.FullName, "--output", $Generated)
}
# Vergil mode's CPlNewVergil (tools/prepare_new_vergil.py): his motions (NVERGIL.BIN) and tables.
$NewVergilHeader = Join-Path $Generated "new_vergil_data.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $NewVergilHeader) -or -not (Test-Path -LiteralPath (Join-Path $Build "NVERGIL.BIN")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_new_vergil.py")).LastWriteTime -gt (Get-Item -LiteralPath $NewVergilHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Push-Location (Join-Path $Root "tools")
    try { Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_new_vergil.py"), $Iso.FullName, "--output", $Build, "--header", $NewVergilHeader) } finally { Pop-Location }
}

$ArkhamHeader = Join-Path $Generated "boss_arkham_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $ArkhamHeader) -or
    -not (Test-Path -LiteralPath (Join-Path $Generated "boss_arkham_attacks.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_arkham.py")).LastWriteTime -gt (Get-Item -LiteralPath $ArkhamHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_arkham.py"), $Iso.FullName, "--output", $Generated)
}

$DoppelHeader = Join-Path $Generated "boss_doppel_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $DoppelHeader) -or
    -not (Test-Path -LiteralPath (Join-Path $Generated "boss_doppel_regions.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_doppelganger.py")).LastWriteTime -gt (Get-Item -LiteralPath $DoppelHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_doppelganger.py"), $Iso.FullName, "--output", $Generated)
}

$GeryonHeader = Join-Path $Generated "boss_geryon_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $GeryonHeader) -or
    -not (Test-Path -LiteralPath (Join-Path $Generated "boss_geryon_windows.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_geryon.py")).LastWriteTime -gt (Get-Item -LiteralPath $GeryonHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_geryon.py"), $Iso.FullName, "--output", $Generated)
}

$PortableLogo = Join-Path $Root ".tools\branding\dmc3_portable.png"
$BrandingStamp = Join-Path $Build "branding-source.txt"
$BrandingKey = if (Test-Path -LiteralPath $PortableLogo) { (Get-FileHash -LiteralPath $PortableLogo -Algorithm SHA256).Hash } else { "disc" }
$BrandingChanged = -not (Test-Path -LiteralPath $BrandingStamp)
if (-not $BrandingChanged) { $BrandingChanged = (Get-Content -LiteralPath $BrandingStamp -Raw).Trim() -ne $BrandingKey }
$XmbStale = -not (Test-Path -LiteralPath (Join-Path $Build "ICON0.PNG")) -or -not (Test-Path -LiteralPath (Join-Path $Build "PIC1.PNG"))
if (-not $XmbStale) {
    foreach ($ArtSource in @("tools\prepare_xmb.py", "tools\portable_branding.py")) {
        if ((Get-Item (Join-Path $Root $ArtSource)).LastWriteTime -gt (Get-Item (Join-Path $Build "ICON0.PNG")).LastWriteTime) { $XmbStale = $true }
    }
}
if ($Regenerate -or $BrandingChanged -or $XmbStale) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    $Python = (Get-Command python -ErrorAction Stop).Source
    Invoke-Native $Python @((Join-Path $Root "tools\prepare_xmb.py"), $Iso.FullName, "--output", $Build, "--focus", "0.6", "--top", "0.02")
}

$LeviathanHeader = Join-Path $Generated "boss_leviathan_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $LeviathanHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_leviathan.py")).LastWriteTime -gt (Get-Item -LiteralPath $LeviathanHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_leviathan.py"), $Iso.FullName, "--output", $Generated)
}

$NausikaHeader = Join-Path $Generated "boss_nausika_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $NausikaHeader) -or
    (Get-Item (Join-Path $Root "tools\prepare_nausika.py")).LastWriteTime -gt (Get-Item $NausikaHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_nausika.py"), $Iso.FullName, "--output", $Generated)
}
$Mission13Header = Join-Path $Generated "mission13_runtime.h"
if ($Regenerate -or -not (Test-Path $Mission13Header) -or
    (Get-Item (Join-Path $Root "tools\prepare_mission13.py")).LastWriteTime -gt (Get-Item $Mission13Header).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_mission13.py"), $Iso.FullName, "--output", $Generated)
}
$Mission8Header = Join-Path $Generated "mission8_runtime.h"
if ($Regenerate -or -not (Test-Path -LiteralPath $Mission8Header) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_mission8.py")).LastWriteTime -gt (Get-Item -LiteralPath $Mission8Header).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_mission8.py"), $Iso.FullName, "--output", $Generated)
}

$MenuBin = Join-Path $Build "MENU.BIN"
$MenuStale = -not (Test-Path -LiteralPath $MenuBin) -or -not (Test-Path -LiteralPath (Join-Path $Generated "menu_runtime.h"))
if (-not $MenuStale) {
    foreach ($ArtSource in @("tools\prepare_menu.py", "tools\portable_branding.py")) {
        if ((Get-Item (Join-Path $Root $ArtSource)).LastWriteTime -gt (Get-Item $MenuBin).LastWriteTime) { $MenuStale = $true }
    }
}
if ($Regenerate -or $BrandingChanged -or $MenuStale) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    $Python = (Get-Command python -ErrorAction Stop).Source
    Invoke-Native $Python @((Join-Path $Root "tools\prepare_menu.py"), $Iso.FullName, "--output", $MenuBin, "--header", (Join-Path $Generated "menu_runtime.h"))
}
$MapBin = Join-Path $Build "MAP.BIN"
if ($Regenerate -or -not (Test-Path -LiteralPath $MapBin) -or -not (Test-Path -LiteralPath (Join-Path $Generated "map_runtime.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_map.py")).LastWriteTime -gt (Get-Item -LiteralPath $MapBin).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_map.py"), $Iso.FullName, "--output", $MapBin, "--header", (Join-Path $Generated "map_runtime.h"))
}
$FileBin = Join-Path $Build "FILE.BIN"
if ($Regenerate -or -not (Test-Path -LiteralPath $FileBin) -or -not (Test-Path -LiteralPath (Join-Path $Generated "file_runtime.h")) -or
    (Get-Item -LiteralPath (Join-Path $Root "tools\prepare_file.py")).LastWriteTime -gt (Get-Item -LiteralPath $FileBin).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    Push-Location (Join-Path $Root "tools")
    try { Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\prepare_file.py"), $Iso.FullName, "--output", $FileBin, "--header", (Join-Path $Generated "file_runtime.h"), "--pages", (Join-Path $Build "FILEPAGE.BIN"), "--movies", (Join-Path $Build "MOVIES")) } finally { Pop-Location }
}
Set-Content -LiteralPath $BrandingStamp -Value $BrandingKey -Encoding ascii

if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Generated "hud_runtime.h"))) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    $Python = (Get-Command python -ErrorAction Stop).Source
    Invoke-Native $Python @((Join-Path $Root "tools\prepare_hud.py"), $Iso.FullName, "--output", $Generated)
}

if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Generated "fx_runtime.h"))) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter "*.iso" | Select-Object -First 1
    $Python = (Get-Command python -ErrorAction Stop).Source
    Invoke-Native $Python @((Join-Path $Root "tools\prepare_fx.py"), $Iso.FullName, "--output", $Generated)
}

$NativeFxHeader = Join-Path $Generated 'native_fx_runtime.h'
if ($Regenerate -or -not (Test-Path -LiteralPath $NativeFxHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root 'tools/native_fx.py')).LastWriteTime -gt (Get-Item -LiteralPath $NativeFxHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter '*.iso' | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root 'tools/native_fx.py'), $Iso.FullName, '--output', $Generated)
}

$VanguardHeader = Join-Path $Generated 'vanguard_ai.h'
if ($Regenerate -or -not (Test-Path -LiteralPath $VanguardHeader) -or
    -not (Test-Path -LiteralPath (Join-Path $Generated 'vanguard_fx_runtime.h')) -or
    (Get-Item -LiteralPath (Join-Path $Root 'tools\vanguard_fx.py')).LastWriteTime -gt (Get-Item -LiteralPath $VanguardHeader).LastWriteTime -or
    (Get-Item -LiteralPath (Join-Path $Root 'tools\prepare_vanguard.py')).LastWriteTime -gt (Get-Item -LiteralPath $VanguardHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter '*.iso' | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root 'tools\prepare_vanguard.py'), $Iso.FullName, '--output', $Generated)
}

$CameraHeader = Join-Path $Generated 'camera_runtime.h'
if ($Regenerate -or -not (Test-Path -LiteralPath $CameraHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root 'tools\gen_rooms.py')).LastWriteTime -gt (Get-Item -LiteralPath $CameraHeader).LastWriteTime -or
    (Get-Item -LiteralPath (Join-Path $Root 'tools\gen_cameras.py')).LastWriteTime -gt (Get-Item -LiteralPath $CameraHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter '*.iso' | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root 'tools\gen_cameras.py'), $Iso.FullName, '--header', $CameraHeader)
}
# The event scripts' messages: text and blocks from the player's disc, into a local header (never committed).
$MessagesHeader = Join-Path $Generated 'messages_runtime.h'
if ($Regenerate -or -not (Test-Path -LiteralPath $MessagesHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root 'tools\gen_messages.py')).LastWriteTime -gt (Get-Item -LiteralPath $MessagesHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter '*.iso' | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root 'tools\gen_messages.py'), $Iso.FullName, '--header', $MessagesHeader)
}
# Mission 20's staff roll (tools/prepare_staffroll.py): STAFF_00-35.BIN beside the EBOOT, from the player's disc.
if ($Regenerate -or -not (Test-Path -LiteralPath (Join-Path $Build 'STAFF_35.BIN'))) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter '*.iso' | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root 'tools\prepare_staffroll.py'), $Iso.FullName, '--output', $Build)
}
# Cached stage files can predate the collision-grid extent fix. Regenerate only
# those whose grids omit native collision vertices; fresh files pass read-only.
Invoke-Native $Python @((Join-Path $Root "tools\audit_stage_grids.py"), "--repair")

$ChessHeader = Join-Path $Generated 'chess_runtime.h'
if ($Regenerate -or -not (Test-Path -LiteralPath $ChessHeader) -or
    (Get-Item -LiteralPath (Join-Path $Root 'tools\prepare_chess.py')).LastWriteTime -gt (Get-Item -LiteralPath $ChessHeader).LastWriteTime) {
    $Iso = Get-ChildItem -LiteralPath $Root -File -Filter '*.iso' | Select-Object -First 1
    Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root 'tools\prepare_chess.py'), $Iso.FullName, '--output', $ChessHeader)
}
# The data packs (docs/DATA_FREE_EBOOT.md): each listed header's tables go to DP_<NAME>.BIN beside the EBOOT, and the
# code sees a stub with no data (tools/header2bin.py, checked against psp-gcc's own layout here).
$DataPacks = @("unlock_runtime", "music_runtime", "model_runtime", "coat_runtime", "rebellion_runtime", "cerberus_runtime", "agni_runtime", "nevan_runtime", "beowulf_runtime", "ebony_runtime", "ivory_runtime", "shotgun_runtime", "artemis_runtime", "spiral_runtime", "kalina_runtime", "trail_runtime", "dante_shadow_runtime", "dante_caps_runtime", "sfx_runtime", "chess_knight_runtime", "agni_rudra_scripts", "boss_cerberus_scripts", "boss_cerberus_runtime", "boss_cerberus_motions", "boss_arkham_attacks", "boss_arkham_runtime", "boss_arkham_motions", "boss_geryon_windows", "boss_geryon_runtime", "boss_geryon_motions", "boss_vergil_scripts", "boss_vergil_runtime", "boss_vergil_motions", "boss_vergilpl_motions", "vergil_player_data", "new_vergil_data", "boss_doppel_regions", "boss_doppel_runtime", "boss_doppel_motions", "boss_leviathan_runtime", "boss_leviathan_motions", "boss_nausika_runtime", "boss_nausika_motions", "mission8_runtime", "mission13_runtime", "menu_runtime", "gallery_runtime", "file_runtime", "map_runtime", "enemy_ai_runtime", "enemy_shadow_runtime", "enemy_runtime", "gigapede_runtime", "jester_props_runtime", "lady_wire_runtime", "arachne_scripts", "soul_eater_scripts", "beowulf_scripts", "beowulf_groups", "devil_runtime", "vanguard_ai", "vanguard_runtime", "vanguard_motions", "vanguard_fx_runtime", "rooms_runtime", "camera_runtime", "room_fx_runtime", "set_models_runtime", "blocks_runtime", "hourglass_runtime", "crystal_runtime", "secret_orbs_runtime", "chess_runtime", "seal_hand_runtime", "messages_runtime", "bloody_palace_runtime", "hud_runtime", "native_fx_runtime", "fx_runtime", "motion_runtime", "combat_data")
$GeneratedStub = Join-Path $Build "generated_stub"
New-Item -ItemType Directory -Force -Path $GeneratedStub | Out-Null
Get-ChildItem -LiteralPath $GeneratedStub -File | Where-Object {   # a stub not on the list would shadow its header
    $stem = $_.BaseName -replace '^dp_', ''
    ($_.Name -ne "dp_all.c") -and ($DataPacks -notcontains $stem)
} | Remove-Item -Force
$PackFiles = $DataPacks | ForEach-Object { "DP_" + ($_ -replace '_runtime$', '').ToUpper() + ".BIN" }
Get-ChildItem -LiteralPath $Build -File -Filter "DP_*.BIN" | Where-Object { $PackFiles -notcontains $_.Name } | Remove-Item -Force   # packs no longer listed
foreach ($pack in $DataPacks) {
    $full = Join-Path $Generated "$pack.h"
    $stubHeader = Join-Path $GeneratedStub "$pack.h"
    if ($Regenerate -or -not (Test-Path -LiteralPath $stubHeader) -or (Get-Item -LiteralPath $full).LastWriteTime -gt (Get-Item -LiteralPath $stubHeader).LastWriteTime -or
        (Get-Item -LiteralPath (Join-Path $Root "tools\header2bin.py")).LastWriteTime -gt (Get-Item -LiteralPath $stubHeader).LastWriteTime) {
        Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\header2bin.py"), $full, "--types", $Generated, "--more-types", $Source, "--out", $Build, "--stub", $GeneratedStub, "--verify", $CrossBin)
    }
}
# The bosses' and two missions' packs load when a room needs them (psp/testroom/lazy.c), not at boot.
$LazyPacks = @("boss_cerberus_scripts", "boss_cerberus_runtime", "boss_cerberus_motions", "boss_vergil_scripts", "boss_vergil_runtime", "boss_vergil_motions", "boss_leviathan_runtime", "boss_leviathan_motions", "boss_nausika_runtime", "boss_nausika_motions", "mission8_runtime", "boss_geryon_windows", "boss_geryon_runtime", "boss_geryon_motions", "boss_doppel_regions", "boss_doppel_runtime", "boss_doppel_motions", "boss_arkham_attacks", "boss_arkham_runtime", "boss_arkham_motions", "boss_vergilpl_motions", "mission13_runtime")
$BootPacks = $DataPacks | Where-Object { $LazyPacks -notcontains $_ }
$DpAll = @("/* Generated by tools/build_testroom.ps1: the data packs loaded at boot (the rest: lazy.c). */", '#include "dpack.h"') + ($BootPacks | ForEach-Object { "int dp_load_$_(void);" }) +
    @("int dp_load_all(void) {", "    int ok = 1;") + ($BootPacks | ForEach-Object { "    ok &= dp_load_$_();" }) + @("    return ok;", "}")
Set-Content -LiteralPath (Join-Path $GeneratedStub "dp_all.c") -Value $DpAll -Encoding ascii
$CFlags = @(
    "-O2", "-G0", "-Wall", "-Wextra", "-fno-strict-aliasing", "-D_PSP_FW_VERSION=600",
    "-I$(Join-Path $SDK 'include')", "-I$GeneratedStub", "-I$Generated", "-I$Source"
)
$WrapFlags = @("-Wl,--wrap=sceGuSync", "-Wl,--wrap=sceIoOpen,--wrap=sceIoClose,--wrap=sceIoRead,--wrap=sceIoLseek")   # menu.c counts finished frames (its atlas cache); dpack.c counts open files
if ($HeapStat) { $CFlags += "-DHEAPSTAT"; $WrapFlags += @("-Wl,--wrap=malloc,--wrap=free,--wrap=memalign,--wrap=calloc,--wrap=realloc") }
$ObjectFiles = @()
foreach ($name in @("main", "options", "player", "camera", "skeleton", "motion", "coat", "cloth", "combat", "stage", "enemy", "vanguard", "cerberus_boss", "bullets", "hud", "fx", "nfx", "menu", "movie", "orbs", "leviathan_boss", "mission8", "vergil_boss", "vergil_player", "mission6", "nausika", "agni_rudra", "nevan_boss", "mission7", "jester", "dullahan", "mission10", "mission11", "geryon_boss", "mission12", "mission14", "fallen", "mission15", "lady_boss", "doppelganger_boss", "mission17", "bishop", "royal", "queen", "king", "mission13", "arkham_boss", "mission19", "mission18", "secret_missions", "needles", "messages", "blocks", "spheres", "wagon", "demo", "music", "sfx", "credits_fight", "demo_cloth", "pfx", "bloody_palace", "heapstat", "near_clip", "chess", "rook", "gimmick_models", "set_models", "style", "post_fx", "shadow", "gameover", "savegame", "result", "unlocks", "new_vergil", "dpack", "lazy")) {
    $obj = Join-Path $Objects "$name.o"
    Invoke-Native "psp-gcc.exe" ($CFlags + @("-c", (Join-Path $Source "$name.c"), "-o", $obj))
    $ObjectFiles += $obj
}
foreach ($name in @("dp_all") + ($DataPacks | ForEach-Object { "dp_$_" })) {   # the packs' loaders (generated)
    $obj = Join-Path $Objects "$name.o"
    Invoke-Native "psp-gcc.exe" ($CFlags + @("-c", (Join-Path $GeneratedStub "$name.c"), "-o", $obj))
    $ObjectFiles += $obj
}

$Elf = Join-Path $Build "testroom.elf"
Invoke-Native "psp-gcc.exe" (@("-L$(Join-Path $SDK 'lib')", "-Wl,-zmax-page-size=128") + $WrapFlags + $ObjectFiles + @(
    "-lpspgum", "-lpspgu", "-lpspge", "-lpspdebug", "-lpspdisplay", "-lpspctrl", "-lpsppower", "-lpspjpeg", "-lpspaudio", "-lpsputility", "-lm",
    "-o", $Elf
))
Invoke-Native "psp-fixup-imports.exe" @($Elf)

# The same objects as a PRX, for PSPLINK: pspsh runs it straight from this folder over USB.
$PrxElf = Join-Path $Build "testroom_prx.elf"
Invoke-Native "psp-gcc.exe" (@("-L$(Join-Path $SDK 'lib')", "-specs=$(Join-Path $SDK 'lib\prxspecs')", "-Wl,-q,-T$(Join-Path $SDK 'lib\linkfile.prx')", "-Wl,-zmax-page-size=128") + $WrapFlags + $ObjectFiles + @((Join-Path $SDK 'lib\prxexports.o'),
    "-lpspgum", "-lpspgu", "-lpspge", "-lpspdebug", "-lpspdisplay", "-lpspctrl", "-lpsppower", "-lpspjpeg", "-lpspaudio", "-lpsputility", "-lm",
    "-o", $PrxElf
))
Invoke-Native "psp-fixup-imports.exe" @($PrxElf)
Invoke-Native "psp-prxgen.exe" @($PrxElf, (Join-Path $Build "testroom.prx"))

# mksfo/pack-pbp are MSYS tools that mishandle Windows paths; run them with
# relative paths from inside the build directory.
$Eboot = Join-Path $Build "EBOOT.PBP"
Push-Location -LiteralPath $Build
try {
    Invoke-Native "mksfoex.exe" @("-d", "MEMSIZE=1", "Devil May Cry 3 Portable", "PARAM.SFO")
    Invoke-Native "psp-strip.exe" @("testroom.elf", "-o", "testroom_strip.elf")
    # The XMB's icon and background (tools/prepare_xmb.py), when they've been made.
    $Icon0 = if (-not $Publish -and (Test-Path -LiteralPath "ICON0.PNG")) { "ICON0.PNG" } else { "NULL" }
    $Pic1 = if (-not $Publish -and (Test-Path -LiteralPath "PIC1.PNG")) { "PIC1.PNG" } else { "NULL" }
    Invoke-Native "pack-pbp.exe" @("EBOOT.PBP", "PARAM.SFO", $Icon0, "NULL", "NULL", $Pic1, "NULL", "testroom_strip.elf", "NULL")
}
finally { Pop-Location }
# No game data left in the executable (docs/DATA_FREE_EBOOT.md).
Invoke-Native (Get-Command python -ErrorAction Stop).Source @((Join-Path $Root "tools\check_data_free.py"), "--build", $Build, "--elf", (Join-Path $Build "testroom_strip.elf"),
    "--sources", $Source, "--packs", (Join-Path $Root "tools\build_testroom.ps1"))
Write-Log ("Test room build completed: {0} ({1:N0} bytes)" -f $Eboot, (Get-Item -LiteralPath $Eboot).Length)

