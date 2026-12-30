# Test only: one hidden game start (DA2 Community Patch\test\probe\run-hidden-ea.ps1) with files laid out like the game folder.
# -Tree <folder>[,<folder>]: copied into "Dragon Age II" for the run (bin_ship, packages, Mods), removed afterwards.
# -Stage <folder>: files for the Documents override (at least one). -Collect <names below the game folder>: copied to -Out first.
# The user's installed mods (every file in bin_ship\override that is not in this list of the game's own) step aside for the
# run; afterwards bin_ship, the override folder and Mods must be hash-equal, as Characters and Settings (run-probe checks those).
param([Parameter(Mandatory)][string[]]$Tree, [Parameter(Mandatory)][string]$Stage, [Parameter(Mandatory)][string]$Out, [string[]]$Collect = @(),
      [string]$Save = 'Marian\Saves\Slot_1\HightownNight.das', [int]$TimeoutSec = 240, [int]$WaitMin = 240, [string]$IniSet = '', [switch]$NoOverride, [switch]$Protect)  # NoOverride: the game directory has no override folder, as after a fresh install. Protect: nothing can be created in Mods
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot; $mods = Split-Path $root  # the test tools of the other mods lie beside this repository
$cp = "$mods\DA2 Community Patch"
$game = $env:DA2_DIR; if (-not $game -or -not (Test-Path "$game\bin_ship\DragonAge2.exe")) { throw 'set DA2_DIR to the Dragon Age II folder' }
$user = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'BioWare\Dragon Age 2'
$away = "$root\build\installed"
$places = 'bin_ship', 'packages\core\override', 'Mods'
function Get-State {
    $h = [ordered]@{}
    foreach ($p in $places) { if (Test-Path -LiteralPath "$game\$p") { Get-ChildItem -LiteralPath "$game\$p" -Recurse -Force | Sort-Object FullName | ForEach-Object {
        $h[$_.FullName.Substring($game.Length + 1)] = if ($_.PSIsContainer) { 'folder' } else { (Get-FileHash -LiteralPath $_.FullName).Hash } } } }
    $h
}
$own = 'Core', 'DragonAge2.exe', 'DragonAge2.par', 'DragonAge2Config.exe', 'binkw32.dll', 'cudart32_30_9.dll', 'da2gdf.dll', 'msvcp71.dll', 'msvcr71.dll', 'nxcharacter.dll', 'physxcooking.dll', 'physxcore.dll', 'physxloader.dll', 'umbra32.dll', 'unrar.dll'
if (-not (Get-ChildItem "$user\Characters" -Recurse -File -ErrorAction SilentlyContinue)) { throw 'Characters is empty: nothing would be backed up (EA cloud sync, see testing\DragonAge2.md)' }
if (-not (Test-Path "$user\Characters\$Save")) { throw "no save $Save" }
New-Item -ItemType Directory -Force $Out | Out-Null
. "$mods\tools\selftest-common.ps1"
$frozen = Save-Build ($Tree + $Stage)
$Tree = $Tree | ForEach-Object { "$frozen\$(Split-Path $_ -Leaf)" }; $Stage = "$frozen\$(Split-Path $Stage -Leaf)"
Enter-GameLock 'DA2' $WaitMin 6>$null
$env:DA2_LOCK_HELD = '1'; $bad = 0
try {
    if (Get-Process DragonAge2 -ErrorAction SilentlyContinue) { throw 'the game is running' }
    if (Test-Path $away) { throw "$away still holds the user's files from a broken run: put them back first" }
    $before = Get-State
    $moved = @()
    try {
        New-Item -ItemType Directory $away, "$away\bin_ship", "$away\override" | Out-Null
        foreach ($f in Get-ChildItem "$game\bin_ship" -Force | Where-Object Name -notin $own) { Move-Item -LiteralPath $f.FullName "$away\bin_ship"; $moved += , @("$away\bin_ship\$($f.Name)", $f.FullName) }
        foreach ($f in Get-ChildItem "$game\packages\core\override" -Force) { Move-Item -LiteralPath $f.FullName "$away\override"; $moved += , @("$away\override\$($f.Name)", $f.FullName) }
        if (Test-Path "$game\Mods") { Move-Item "$game\Mods" "$away\Mods"; $moved += , @("$away\Mods", "$game\Mods") }
        if ($NoOverride) { Remove-Item "$game\packages\core\override" }  # empty now; without -Recurse it cannot take anything along
        $clean = Get-State
        foreach ($t in $Tree) { Copy-Item "$t\*" $game -Recurse -Force }
        if ($Protect) { icacls "$game\Mods" /deny '*S-1-1-0:(OI)(CI)(WD,AD)' | Out-Null; if ($LASTEXITCODE) { throw 'icacls failed' }  # goes with the folder
            $temps = $env:TEMP, [Environment]::GetEnvironmentVariable('TEMP', 'User') | Select-Object -Unique | ForEach-Object { "$_\DA2ModFramework" } }
        $env:DA2_INI_SET = "LastPlayedGame=$user\Characters\$Save" + $(if ($IniSet) { ";$IniSet" })
        & "$cp\test\probe\run-hidden-ea.ps1" -Stage $Stage -Log "$Out\run.log" -TimeoutSec $TimeoutSec | Out-Null
        foreach ($c in $Collect) { Get-Item "$game\$c" -ErrorAction SilentlyContinue | Copy-Item -Destination $Out -Recurse -Force }
        if ($Protect) { foreach ($t in $temps) { if (Test-Path $t) { Get-ChildItem $t -Recurse | ForEach-Object FullName | Set-Content "$Out\temp.txt"; Copy-Item "$t\DA2ModFramework.log" $Out; Remove-Item $t -Recurse } } }
        # what is left of the run itself, before the clean-up: the framework must have removed its cache
        (Get-State).Keys | Where-Object { -not $clean.Contains($_) } | Set-Content "$Out\left.txt"
    }
    finally {
        Get-Process DragonAge2 -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$game\*" } | Stop-Process -Force
        if ($clean) {
            foreach ($p in $places) { if (Test-Path "$game\$p") { Get-ChildItem -LiteralPath "$game\$p" -Recurse -Force | Sort-Object { -$_.FullName.Length } | ForEach-Object {
                if (-not $clean.Contains($_.FullName.Substring($game.Length + 1))) { Remove-Item -LiteralPath $_.FullName -Recurse -Force } } } }
            if (Test-Path "$game\Mods") { Remove-Item "$game\Mods" -Recurse -Force }
        }
        New-Item -ItemType Directory -Force "$game\packages\core\override" | Out-Null
        foreach ($m in $moved) { Move-Item -LiteralPath $m[0] $m[1] }
        Get-ChildItem $away -Recurse -Directory | Sort-Object { -$_.FullName.Length } | Remove-Item; Remove-Item $away
    }
    $after = Get-State
    $diff = @($before.Keys + $after.Keys | Sort-Object -Unique | Where-Object { $before[$_] -ne $after[$_] })
    if ($diff) { "FAIL game folder differs: $($diff -join ', ')"; $bad = 1 } else { "PASS game folder restored (hash-equal, $($after.Count) entries)" }
    $run = @(Get-Content "$Out\run.log")
    foreach ($d in 'Characters', 'Settings') { if ($run -match "^PASS $d restored") { "PASS $d restored (hash-equal)" } else { "FAIL $d not confirmed as restored"; $bad = 1 } }
    $run | Where-Object { $_ -match '^(ERROR|MARK|INFO kept|FAIL game never started)' }
}
finally { Remove-Item Env:DA2_LOCK_HELD, Env:DA2_INI_SET -ErrorAction SilentlyContinue; Exit-GameLock }
exit $bad
