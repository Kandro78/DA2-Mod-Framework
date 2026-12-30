# Builds build\release\winmm.dll and the test build build\selftest\winmm.dll (/DMF_SELFTEST, never shipped).
# Needs Visual Studio 2022 or its Build Tools with "Desktop development with C++". VS 2022 on purpose: virus scanners flagged
# DLLs of this kind from a newer compiler. -VsDir names the folder if it isn't found.
# -ScriptCompiler <command>: also compiles the example mods' scripts; it is called with <file.nss> <out folder>.
# -Tests: only the test programs (offline.exe, vfs.exe, mftest.dll), into build.
param([string]$VsDir, [string[]]$ScriptCompiler, [switch]$Tests)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot; $t0 = Get-Date
if (-not $VsDir) {
    $find = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $find) { $VsDir = & $find -products * -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -Last 1 }
}
$vars = "$VsDir\VC\Auxiliary\Build\vcvars32.bat"
if (-not $VsDir -or -not (Test-Path $vars)) { throw 'Visual Studio 2022 with the C++ tools was not found; name its folder with -VsDir' }
if ($Tests) {
    New-Item -ItemType Directory -Force "$root\build" | Out-Null
    Set-Content "$root\build\tests.cmd" -Encoding Ascii @"
@call "%~1" >nul 2>&1
cd /d "%~dp0..\test"
for %%t in (offline vfs) do cl /nologo /O2 /MT /EHsc /W3 /utf-8 /std:c++17 /DNOMINMAX /DUNICODE /D_UNICODE /Fo..\build\%%t.obj /Fe..\build\%%t.exe %%t.cpp user32.lib || exit /b 1
cl /nologo /LD /O2 /MT /W3 /EHsc /Fo..\build\plugin.obj /Fe..\build\mftest.dll plugin\plugin.cpp
"@
    # not -Wait: that also waits for the compiler's telemetry process, which may stay for minutes
    $p = Start-Process cmd.exe "/c `"`"$root\build\tests.cmd`" `"$vars`"`"" -NoNewWindow -PassThru; $null = $p.Handle; $p.WaitForExit()
    exit $p.ExitCode
}
$jobs = foreach ($b in @{ Name = 'release'; Def = '/DNDEBUG' }, @{ Name = 'selftest'; Def = '/DMF_SELFTEST /I..\test' }) {
    $out = "$root\build\$($b.Name)"; New-Item -ItemType Directory -Force "$out\obj" | Out-Null
    # relative paths only: the compiler writes them into the DLL
    $rel = "..\build\$($b.Name)"; $im = '..\third_party\imgui'
    $lib = if (Test-Path "$out\obj\imgui_widgets.obj") { "$rel\obj\imgui*.obj" } else { ('imgui', 'imgui_draw', 'imgui_tables', 'imgui_widgets', 'imgui_impl_dx11' | ForEach-Object { "$im\$_.cpp" }) -join ' ' }
    Set-Content "$out\obj\build.cmd" -Encoding Ascii @"
@call "%~1" >nul 2>&1
cd /d "%~dp0..\..\..\src"
cl /nologo /LD /MP4 /O2 /W3 /utf-8 /external:W0 /external:I$im /MT /EHsc /std:c++17 /DNOMINMAX /DUNICODE /D_UNICODE $($b.Def) /Fo$rel\obj\ framework.cpp $lib user32.lib advapi32.lib shell32.lib d3dcompiler.lib dxguid.lib /link /OUT:$rel\winmm.dll /IMPLIB:$rel\obj\winmm.lib
"@
    @{ Name = $b.Name; Out = $out; P = Start-Process cmd.exe "/c `"`"$out\obj\build.cmd`" `"$vars`" > `"$out\obj\build.log`" 2>&1`"" -WindowStyle Hidden -PassThru }
}
foreach ($j in $jobs) {
    $null = $j.P.Handle; $j.P.WaitForExit()
    Get-Content "$($j.Out)\obj\build.log" | Where-Object { $_ -match '(error|warning) (C|LNK)\d' } | ForEach-Object { "$($j.Name): $_" }
    if ($j.P.ExitCode) { throw "$($j.Name) build failed, see build\$($j.Name)\obj\build.log" }
}
if ($ScriptCompiler) {
    foreach ($s in Get-ChildItem "$root\Examples\*\source\*.nss") {
        $more = @($ScriptCompiler | Select-Object -Skip 1)
        & $ScriptCompiler[0] @more $s.FullName "$($s.Directory.Parent.FullName)\override"; if ($LASTEXITCODE) { throw "$($s.Name) failed" }
    }
}
$text = { $b = [IO.File]::ReadAllBytes("$root\build\$($args[0])\winmm.dll"); [Text.Encoding]::ASCII.GetString($b) + [Text.Encoding]::Unicode.GetString($b) }
if ((& $text release).Contains('MFTEST')) { throw 'the release DLL holds test code' }
if (-not (& $text selftest).Contains('MFTEST')) { throw 'the test build has no test code (the check above would prove nothing)' }
'built in {0:N1} s: release {1} bytes' -f ((Get-Date) - $t0).TotalSeconds, (Get-Item "$root\build\release\winmm.dll").Length
