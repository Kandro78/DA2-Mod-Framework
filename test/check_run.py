"""Judges a run of test/game.ps1. Usage: py test/check_run.py <out folder> five|conflict|plain (no other mod, no override folder in the game directory)|protected (Mods cannot be written to)|pack (texts, a table and a script in a loose .erf)|real"""
import os, re, sys
out, kind = sys.argv[1:3]
log = open(os.path.join(out, 'DA2ModFramework.log'), encoding='utf-8', errors='replace').read()
run = open(os.path.join(out, 'run.log'), encoding='utf-16').read() if open(os.path.join(out, 'run.log'), 'rb').read(2) == b'\xff\xfe' else open(os.path.join(out, 'run.log'), encoding='utf-8-sig', errors='replace').read()
left = open(os.path.join(out, 'left.txt'), 'rb').read()
fails = 0


def check(name, ok):
    global fails
    print('PASS' if ok else 'FAIL', name); fails += not ok


def has(name, pattern, text=log):
    check(name, re.search(pattern, text, re.M | re.I) is not None)


has('version known', r'version 1\.04')
has('test reached its end', r'MFTEST done')
has('files merged', r'merged \d+ files in')
check('no unexpected error', not re.search(r'ERROR(?! PLUGIN ZPlugin: its (?:tick|key callback) crashed)', log))
has('a crashing callback is switched off, the game goes on', r'ZPlugin: its tick crashed and is switched off')
has('Mod A text in the game', r'heard .*: name Shield Bash ' + (r'\(Mod A\)' if kind != 'conflict' else r'\(conflict\)'))
has('Mod B text in the game', r'heard .*: desc .*Mod B')
has('table: cost', r'heard .*: cost +5\.0+$')
has('table: cooldown', r'heard .*: cooldown +' + ('9' if kind == 'conflict' else '8') + r'\.0+$')
has('Community Patch cell', r'heard .*: patch \d+')
has('hook on module_core ran', r'\[script ModA\]')
has('hook on rules_core ran', r'\[script ModB\]')
has('key of a mod', r'\[ZPlugin\] key pressed')
has('mod list opened', r'mod list shown')
has('mod list counted both failed callbacks', r'MFTEST list closed, errors 2$')
check('two presses, only the failing callback was disabled', log.count('its key callback crashed') == 1 and log.count('[ZPlugin] key pressed') == 2)
has('a script run from a message', r'script from a message 1')
has('its own line is heard', r'heard .*: nested')
has("the game's own texts are there (key name)", r"MFTEST key name 'F6'")
has('text lookup of a DLL', r'\[ZPlugin\] text 379934 \(\d+\): ')
has('unknown text gives 0', r'unknown text 0, script name with a space 0')
for m in 'ModA', 'ModB', 'ZPlugin':
    has(m + ' is listed', r'\b' + m + r'\b')
check('no cache files left behind', b'_cache\\' not in left.replace(b'\0', b''))
for d in 'Characters', 'Settings':
    has(d + ' restored', '^PASS ' + d + ' restored', run)
if kind == 'five':
    for name, f, p in ('Cheat Menu', 'DA2CheatMenu.log', r'\bF8\b|overlay|ready'), ('Wave Overhaul', 'DA2WaveOverhaul.log', r'\S'):
        path = os.path.join(out, f)
        has(name + ' ran', p, open(path, encoding='utf-8', errors='replace').read() if os.path.exists(path) else '')
elif kind == 'protected':
    has('it says so', r'the Mods folder is write-protected')
    has('the list names the place of the log', r'MFTEST log at %TEMP%')
    check('no merged file is left in the temp folder', not re.search(r'_cache.', open(os.path.join(out, 'temp.txt'), encoding='utf-8', errors='replace').read()))
elif kind == 'pack':
    has('text of the pack', r'heard .*: pack text Berserk \(pack\)')
    has('table row of the pack', r'heard .*: pack cost +77\.0+$')
    has('the conflict with the pack is named', r'CONFLICT table Abilities row 101010 column Cost: ModA "5" wins over override.Pack.mft\.erf "7"')
    has('script of the pack', r'heard .*: pack script')
elif kind == 'real':  # mods of other authors from Nexus, not in this repository: 4664 (in an .erf), 4547 and others
    has('No Talent Requirements: a base game row', r'heard .*: points 0 ')
    has('Haste and Barrier Fix', r'heard .*: haste 1$')
elif kind == 'conflict':
    has('conflict named with its winner', r'CONFLICT .*(ZConflict)')
print('failed:', fails)
sys.exit(fails > 0)
