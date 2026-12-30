"""Zips the release build as build/DA2ModFramework-<version>.zip, laid out like the game folder (the player extracts it into
"Dragon Age II"). Usage: py tools/package_release.py <version>   (after build.ps1 -ScriptCompiler; the version must match MF_VERSION)"""
import os, subprocess, sys, zipfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ver = sys.argv[1]
at = lambda *p: os.path.join(ROOT, *p)
out = at('build', f'DA2ModFramework-{ver}.zip')
if os.path.exists(out):
    sys.exit(f'{out} exists; never reuse a version')
with open(at('build', 'release', 'winmm.dll'), 'rb') as f:
    dll = f.read()
if ('DA2 Mod Framework ' + ver).encode() not in dll or b'MFTEST' in dll:
    sys.exit(f'build/release/winmm.dll is not the release build of {ver}')
D = 'DA2ModFramework/'  # what the player doesn't need for playing, in one folder
files = {'bin_ship/winmm.dll': at('build', 'release', 'winmm.dll'), D + 'AUTHORING.md': at('AUTHORING.md'),
         D + 'da2mf.h': at('src', 'da2mf.h'), D + 'LICENSE-imgui.txt': at('third_party', 'imgui', 'LICENSE.txt')}
for mod, script in ('ModA', 'moda_module'), ('ModB', 'modb_rules'):
    names = ['mod.json', f'source/{script}.nss', f'override/{script}.ncs'] + (['text_en-us.tsv'] if mod == 'ModB' else [])
    for n in names:
        files[f'{D}Examples/{mod}/{n}'] = at('Examples', mod, *n.split('/'))
with open(at('LICENSE'), encoding='utf-8') as f:
    license = f.read() + '\nAI modification and training: ask me first.\n'  # word for word the text on the Nexus permissions page
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    z.writestr(D + 'LICENSE.txt', license)
    z.writestr('Mods/DA2ModFramework.txt', 'Put mods for the DA2 Mod Framework here, each in its own folder.\r\nCreate loadorder.txt here if needed. One folder per line, later wins. Prefix a folder with - to disable it.\r\nRead DA2ModFramework.log after startup. If Mods is write-protected, look in %TEMP%\\DA2ModFramework.\r\n')
    for name, path in files.items():
        z.write(path, name)
if subprocess.run([sys.executable, at('tools', 'check_public.py'), out]).returncode:
    os.remove(out)
    sys.exit('not packaged')
print(out, len(files) + 2, 'files', os.path.getsize(out), 'bytes')
