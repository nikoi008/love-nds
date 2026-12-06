# love-nds: full verification on a Windows machine with BlocksDS and melonDS.
#
#   powershell -ExecutionPolicy Bypass -File tools\verify.ps1
#
# 1. Builds the runtime ROM with BlocksDS (MSYS2 / Wonderful), from clean.
# 2. Packages every example and the API test suite with lovends.
# 3. Boots each ROM in melonDS and saves a screenshot of the window.
# 4. Writes everything to docs\verify\latest\ (summary.md, build.log, *.png).
#
# Options:
#   -NoEmu          build and package only
#   -NoClean        incremental build
#   -Seconds N      time each ROM runs before the screenshot (default 8)
#   -Only name      only this example (e.g. -Only sprites); "api" = test suite
#   -Python, -Msys, -Emu   tool locations

param(
    [string]$Msys = 'C:\msys64\usr\bin\bash.exe',
    [string]$Python = '',
    [string]$Emu = 'C:\Users\Nmsou\Downloads\melonDS-1.1-windows-x86_64\melonDS.exe',
    [int]$Seconds = 8,
    [string]$Only = '',
    [switch]$NoEmu,
    [switch]$NoClean
)

# Native tools report failure through exit codes. 'Stop' would turn every
# line they print on stderr into a terminating error in Windows PowerShell.
$ErrorActionPreference = 'Continue'
$Root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$Out = Join-Path $Root 'docs\verify\latest'
$Roms = Join-Path $Out 'roms'
New-Item -ItemType Directory -Force -Path $Out, $Roms | Out-Null
Get-ChildItem $Out -Filter '*.png' -ErrorAction SilentlyContinue | Remove-Item -Force

$summary = New-Object System.Collections.Generic.List[string]
function Note([string]$s) { Write-Host $s; $summary.Add($s) }

function To-Msys([string]$p) {
    $full = (Resolve-Path $p).Path
    return '/' + $full.Substring(0, 1).ToLower() + $full.Substring(2).Replace('\', '/')
}

function Find-Python {
    if ($Python) { return ,@($Python) }
    if (Get-Command py -ErrorAction SilentlyContinue) { return ,@('py', '-3') }
    if (Get-Command python -ErrorAction SilentlyContinue) { return ,@('python') }
    Write-Error 'Python not found (pass -Python C:\path\to\python.exe)'
    exit 1
}

$stamp = Get-Date -Format 'yyyy-MM-dd HH:mm'
Note "# love-nds verification, $stamp"
Note ''

# --- 1. runtime build ---------------------------------------------------------
$buildLog = Join-Path $Out 'build.log'
$runtimeDir = To-Msys (Join-Path $Root 'runtime')
Write-Host '== building the runtime with BlocksDS'
if (-not $NoClean) {
    & $Msys -lc "bash '$runtimeDir/build.sh' clean" *> $null
}
$buildOut = & $Msys -lc "bash '$runtimeDir/build.sh'" 2>&1 | ForEach-Object { "$_" }
$buildRc = $LASTEXITCODE
$buildOut | Out-File -Encoding utf8 $buildLog
$warnings = @($buildOut | Select-String -Pattern 'warning:').Count
$errors = @($buildOut | Select-String -Pattern 'error:').Count
$runtimeRom = Join-Path $Root 'runtime\runtime.nds'

Note '## Runtime build'
Note ''
if ($buildRc -ne 0 -or -not (Test-Path $runtimeRom)) {
    Note "**FAILED** (exit $buildRc, $errors errors, $warnings warnings). See build.log."
    $summary | Out-File -Encoding utf8 (Join-Path $Out 'summary.md')
    exit 1
}
Note "OK: $errors errors, $warnings warnings (see build.log)."
foreach ($cpu in 'arm9', 'arm7') {
    $line = $buildOut | Select-String -Pattern ('^\s*\d+\s+\d+\s+\d+\s+\d+.*build/' + $cpu + '\.elf') | Select-Object -First 1
    if ($line) {
        $f = ($line.ToString().Trim() -split '\s+')
        Note ("{0} ELF: text {1} B, data {2} B, bss {3} B" -f $cpu.ToUpper(), $f[0], $f[1], $f[2])
    }
}
Note ("runtime.nds: {0} B" -f (Get-Item $runtimeRom).Length)
Note ''

# --- 2. packaging -------------------------------------------------------------------
$py = Find-Python
$lovends = Join-Path $Root 'tools\lovends\lovends.py'
$games = @()
foreach ($d in Get-ChildItem (Join-Path $Root 'examples') -Directory) {
    $games += [pscustomobject]@{ Name = $d.Name; Dir = $d.FullName }
}
$games += [pscustomobject]@{ Name = 'api'; Dir = (Join-Path $Root 'tests\api') }
if ($Only) { $games = @($games | Where-Object { $_.Name -eq $Only }) }

Note '## Packaging (lovends)'
Note ''
Note '| ROM | size | lovends warnings |'
Note '|---|---|---|'
foreach ($g in $games) {
    $rom = Join-Path $Roms ($g.Name + '.nds')
    Remove-Item $rom -ErrorAction SilentlyContinue
    $pyArgs = @()
    if ($py.Length -gt 1) { $pyArgs += $py[1..($py.Length - 1)] }
    $pyArgs += @($lovends, 'build', $g.Dir, '-o', $rom, '--runtime', $runtimeRom)
    $log = & $py[0] @pyArgs 2>&1 | ForEach-Object { "$_" }
    $log | Out-File -Encoding utf8 (Join-Path $Out ($g.Name + '.lovends.log'))
    $warn = @($log | Select-String -Pattern '^warning').Count
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $rom)) {
        Note ("| {0} | **packaging failed** (see {0}.lovends.log) | |" -f $g.Name)
        $g | Add-Member -NotePropertyName Rom -NotePropertyValue $null
        continue
    }
    Note ("| {0} | {1} B | {2} |" -f $g.Name, (Get-Item $rom).Length, $warn)
    $g | Add-Member -NotePropertyName Rom -NotePropertyValue $rom
}
Note ''

# --- 3. melonDS screenshots -----------------------------------------------------------------
if (-not $NoEmu) {
    if (-not (Test-Path $Emu)) { Write-Error "melonDS not found at $Emu (pass -Emu)"; exit 1 }
    Note '## melonDS screenshots'
    Note ''
    Note "Each ROM ran for $Seconds s with no input. Top screen above the bottom screen, as melonDS shows them."
    Note ''
    $capture = Join-Path $PSScriptRoot 'capture.ps1'
    foreach ($g in $games) {
        if (-not $g.Rom) { continue }
        $png = Join-Path $Out ($g.Name + '.png')
        try {
            $r = & $capture -Rom $g.Rom -Out $png -Seconds $Seconds -Emu $Emu -ErrorAction Stop
            Note ("* {0}: ``{0}.png`` ({1})" -f $g.Name, ($r -join ' '))
        } catch {
            Note ("* {0}: capture failed: {1}" -f $g.Name, $_.Exception.Message)
        }
    }
    Note ''
}

$summary | Out-File -Encoding utf8 (Join-Path $Out 'summary.md')
Write-Host ''
Write-Host "Results: $Out\summary.md"
