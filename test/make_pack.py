"""Test only: a loose archive as a mod author would ship it, with a talk table, a table and a script in it.
Usage: py test/make_pack.py <out.erf> <folder with the compiled mft_pack.ncs>   (DA2_DIR = the game folder)"""
import os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), 'DA2 Community Patch', 'tools'))
import extract, gda, tlk  # noqa: E402
from erfhash import fnv1_64  # noqa: E402
GAME = os.environ['DA2_DIR']


def fnv1_32(s):
    h = 0x811c9dc5
    for c in s.encode():
        h = h * 0x1000193 & 0xFFFFFFFF ^ c
    return h


def erf(files, named=True):
    """ERF V3.0, not packed; names stored like in the game's own 2da.rim, or not, like in designerscripts.erf"""
    names = b''.join(n.encode() + b'\0' for n in files) if named else b''
    at, name, toc, data = 48 + len(names) + 28 * len(files), 0, b'', b''
    for n, b in files.items():
        toc += struct.pack('<IQIIII', name if named else 0xFFFFFFFF, fnv1_64(n), fnv1_32(n.rsplit('.', 1)[1]), at + len(data), len(b), len(b))
        name += len(n) + 1; data += b
    return 'ERF V3.0'.encode('utf-16-le') + struct.pack('<4I', len(names), len(files), 0, 0) + bytes(16) + names + toc + data


def tight(b):
    """The column list as the common modding tools write it: 5 bytes per entry, not 8"""
    b = bytearray(b)
    n, data = struct.unpack_from('<I', b, 64)[0], struct.unpack_from('<I', b, 24)[0]
    at = data + struct.unpack_from('<I', b, data)[0] + 4
    old = bytes(b[at:at + 8 * n])
    b[at:at + 8 * n] = b''.join(old[8 * i:8 * i + 5] for i in range(n)).ljust(8 * n, b'\xff')
    struct.pack_into('<I', b, 56, 5)
    return bytes(b)


def abilities(archive, name):
    d, flags, es = extract.entries(GAME + archive)
    return next(gda.load(extract.data(d, flags, o, c, u)) for _, h, o, c, u in es if h == fnv1_64(name))


def files(script):
    with open(GAME + r'\packages\core\data\talktables\core_en-us.tlk', 'rb') as f:
        texts = [(i, 'Berserk (pack)' if i == 379935 else t) for i, t in tlk.strings(f.read())]
    cols, rows = abilities(r'\packages\core\data\2da.rim', 'abi_base.gda')
    old = abilities(r'\packages\core\patch\patch.erf', 'abi_patch.gda')[1][0][0]  # a row BioWare patched, in its old form
    cost = [c[0] for c in cols].index(gda.colhash('Cost'))
    mine = [[7.0 if i == cost and r[0] == 101010 else 77.0 if i == cost else v for i, v in enumerate(r)] for r in rows if r[0] in (101010, 101020)] + [r for r in rows if r[0] == old]
    return {'core_en-us.tlk': tlk.write(texts), 'abi_zz_pack.gda': tight(gda.dump(cols, mine)), 'mft_pack.ncs': script}


if __name__ == '__main__':
    with open(os.path.join(sys.argv[2], 'mft_pack.ncs'), 'rb') as f:
        out = erf(files(f.read()))
    with open(sys.argv[1], 'wb') as f:
        f.write(out)
