"""Run with DA2_DIR set and two unpacked override folders as arguments (Community Patch first)."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
cp, other = map(Path, sys.argv[1:])
rules = 'rules_core.ncs'
plot = 'fen200pt_bitterpill.ncs'
ambush = 'fen200ar_ambush_exterior.ncs'
actor = 'fen200cr_hadriana.utc'
names = [rules, plot, ambush, actor]
numbered = ['rules_core2.ncs', 'fen200pt_bitterpill2.ncs']
hooks = ['mf_potion_pre.ncs', 'mf_bitter_pre.ncs']


def run(*folders):
    dest = temp / str(len(list(temp.iterdir())))
    dest.mkdir()
    log = subprocess.check_output([root / 'build/offline.exe', 'merge', os.environ['DA2_DIR'],
                                   temp / 'Mods', dest, *folders]).decode(errors='replace')
    assert '0 errors' in log, log
    return {f.name: f.read_bytes() for f in dest.iterdir()}, log


with tempfile.TemporaryDirectory(dir=root / 'build') as path:
    temp = Path(path)
    a, b, c = [temp / x for x in 'abc']
    for d in (a, b, c, temp / 'Mods'):
        d.mkdir()
    for src, folder, keys in [(cp, a, names), (other, b, names + numbered)]:
        for name in keys:
            (folder / name).write_bytes((src / name).read_bytes())
    first, log = run(a, b)
    reverse, revlog = run(b, a)
    assert first == reverse and log.count('COMBINED ') == revlog.count('COMBINED ') == 4
    for name, hook, num, offset in zip(names, hooks, numbered, [13, 15]):
        original = (a / name).read_bytes()
        assert first[name].endswith(original[offset + 6:])
        assert first[name][13:offset] == original[13:offset]
        assert first[name].count(hook.encode()) == 1 and num.encode() not in first[hook].lower()
        assert int.from_bytes(first[hook][9:13], 'big') == len(first[hook])
    assert [i for i, x in enumerate((a / ambush).read_bytes()) if x != first[ambush][i]] == [0x3a91, 0x3a92]
    print('PASS both orders, script bodies, return slot, pre-hooks and ambush operand')

    for folder, name, target in ([(d, n, n) for d in (a, b) for n in names] + list(zip([b, b], numbered, names))):
        f = folder / name
        old = f.read_bytes()
        f.write_bytes(old[:-1] + bytes([old[-1] ^ 1]))
        result, log = run(a, b)
        assert result[target] == (b / target).read_bytes() and 'CONFLICT whole file ' + target in log
        f.write_bytes(old)
    (c / rules).write_bytes(b'third')
    assert run(a, b, c)[0][rules] == b'third'
    (c / hooks[1]).write_bytes(b'reserved')
    assert run(b, a, c)[0][plot] == (a / plot).read_bytes()
    (b / numbered[0]).unlink()
    assert run(a, b)[0][rules] == (b / rules).read_bytes()
    print('PASS changed inputs, third provider, occupied hook name and missing companion')
