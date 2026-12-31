"""Regression tests for compiled scripts. DA2_DIR and the sibling Community Patch tools are required."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root.parent / 'DA2 Community Patch/tools'))
import extract
from erfhash import fnv1_64

game = Path(os.environ['DA2_DIR'])
module = 'module_core.ncs'
plot = 'fen200pt_bitterpill.ncs'


def vanilla(folder, name):
    d, f, entries = extract.entries(game / folder / 'patch/patch.rimp')
    return next(extract.data(d, f, o, z, u) for _, h, o, z, u in entries if h == fnv1_64(name))


def value(data, offset, old, new):
    assert data[offset:offset+6] == struct.pack('>BBi', 4, 3, old)
    return data[:offset+2] + struct.pack('>i', new) + data[offset+6:]


def call(name):
    s = (name + '.ncs').encode()
    return (bytes.fromhex('0500006c000460') + struct.pack('>H', len(s)) + s +
            bytes.fromhex('3701fffffff80004050002cd021b00fffffffc'))


def around(data, pre=b'', post=b''):
    pos = 15 if data[13:15] == b'\x02\x03' else 13
    assert data[pos:pos+8] == bytes.fromhex('1e00000000082000')
    return (data[:9] + struct.pack('>I', len(data)+len(pre)+len(post)) + data[13:pos] + pre +
            b'\x1e\x00' + struct.pack('>I', 8+len(post)) + post + data[pos+6:])


def run(*mods):
    with tempfile.TemporaryDirectory(dir=root / 'build') as path:
        dest = Path(path)
        folders = []
        for i, mod in enumerate(mods):
            folder = dest / str(i)
            folder.mkdir()
            for name, data in mod.items():
                (folder / name).write_bytes(data)
            folders.append(folder)
        log = subprocess.check_output([root / 'build/offline.exe', 'merge', game, dest / 'Mods', dest, *folders])
        return {f.name: f.read_bytes() for f in dest.iterdir() if f.is_file()}, log


def check():
    base = vanilla('modules/campaign_base', plot)
    first = value(base, 0x7b8, 10, 2)
    second = value(base, 0x7be, 0, 1)
    both = value(first, 0x7be, 0, 1)
    for a, b in [(first, second), (second, first)]:
        out, log = run({plot: a}, {plot: b})
        assert out[plot] == both and b'0 conflicts' in log, log
    print('PASS independent constants in both orders')
    # Insert NOP before the function body, shifting all its instructions together.
    def shifted(script):
        return script[:9] + struct.pack('>I', len(script)+2) + script[13:23] + b'\x2d\x00' + script[23:]

    for donor, expected in [(value(base, 0x67, 1, 0), value(second, 0x67, 1, 0)),
                            (base[:0xfc]+b'\x07'+base[0xfd:], second[:0xfc]+b'\x07'+second[0xfd:])]:
        for a, b in [(donor, shifted(second)), (shifted(second), donor)]:
            out, log = run({plot: a}, {plot: b})
            assert out[plot] == shifted(expected) and b'mapped edits' in log, log
    repeated = shifted(second + second[23:])
    for bad in [repeated, shifted(value(base, 0x67, 1, 3)), shifted(base[:29]+bytes.fromhex('00000001')+base[33:])]:
        out, log = run({plot: value(base, 0x67, 1, 0)}, {plot: bad})
        assert out[plot] == bad and b'CONFLICT whole file' in log, log
    collision = value(base, 0x7b8, 10, 266)
    for a, b, expected in [(both, collision, value(collision, 0x7be, 0, 1)), (collision, both, both)]:
        out, log = run({plot: a}, {plot: b})
        assert out[plot] == expected and b'wins this operand' in log and b'1 conflicts' in log, log
    print('PASS moved literal and comparison, ambiguous contexts, bad jump, operand priority')
    m = vanilla('packages/core', module)
    a = {module: around(m, call('price_a')), 'price_a.ncs': m}
    b = {module: around(m, post=call('price_b')), 'price_b.ncs': m}
    c = {module: around(m, call('price_c')), 'price_c.ncs': m}
    out, log = run(a, b, c, {module: a[module]})
    assert out[module] == around(m, call('price_a') + call('price_c'), call('price_b')), log
    out, log = run({plot: around(first, call('watch')), 'watch.ncs': m}, {plot: second})
    assert out[plot] == around(both, call('watch')), log
    print('PASS pre/post ordering, duplicate inputs, numeric edits with plot hook')
    # Single-local event wrapper with one conditional branch to the final call.
    head = bytes.fromhex('02100500006c000101fffffff800041b00fffffffc')
    tail = bytes.fromhex('0460000a') + b'backup.ncs' + bytes.fromhex('0301fffffff8000405000079021b00fffffffc2000')
    prefix = head + bytes.fromhex('0403000000001f0000000006')
    wrapper = m[:9] + struct.pack('>I', 21 + len(prefix + tail)) + m[13:21] + prefix + tail
    mod = {module: wrapper, 'backup.ncs': m}
    out, log = run(mod, a)
    helper, = [f for f in out if f.startswith('mf_auto_')]
    assert out[helper][21:] == prefix + tail[-8:]
    assert out[module] == around(m, call(helper[:-4]) + call('price_a')), log
    for invalid in [{module: wrapper}, {module: wrapper, 'backup.ncs': m[:-1]}, {**mod, helper: m}]:
        out, log = run(invalid, a)
        assert b'CONFLICT whole file' in log and out[module] == a[module], log
    # Reassigning the event must retain the full wrapper, including its delegation.
    modified = wrapper.replace(prefix, head + bytes.fromhex('0301fffffffc00040101fffffff800041b00fffffffc'))
    modified = modified[:9] + struct.pack('>I', len(modified)) + modified[13:]
    out, log = run({**mod, module: modified}, a)
    assert not any(n.startswith('mf_auto_') for n in out)
    assert out[module] == around(modified, call('price_a'))
    replacement = m[:9] + struct.pack('>I', len(m)+2) + m[13:21] + b'\x2d\x00' + m[21:]
    delegation = {module: modified, 'backup.ncs': replacement}
    for left, right in [(delegation, {module: replacement}), ({module: replacement}, delegation)]:
        out, log = run(left, right)
        assert out[module] == modified and b'existing delegation' in log, log
    for invalid in [{module: modified}, {module: modified, 'backup.ncs': m}]:
        out, log = run(invalid, {module: replacement})
        assert out[module] == replacement and b'CONFLICT whole file' in log, log
    print('PASS forwarding wrapper, missing or different backup, helper name collision')
    for bad in [value(base, 0x7b8, 10, 266), base[:-1], base[:25] + b'\xff' + base[26:],
                around(base, call('missing')), around(base, call('fen200pt_bitterpill'))]:
        out, log = run({plot: first}, {plot: bad})
        assert out[plot] == bad and b'CONFLICT whole file' in log, log
    print('PASS same operand, truncated input, changed code, missing hook and self hook')


if __name__ == '__main__':
    check()
