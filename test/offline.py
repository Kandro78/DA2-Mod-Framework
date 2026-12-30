"""Test only: runs build/offline.exe over the game's own files and reads the results back with the Community Patch's tools.
Needs that repository beside this one, and DA2_DIR = the game folder. Usage: py test/offline.py   (about a minute; writes only below build/)"""
import glob, os, shutil, struct, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(ROOT), 'DA2 Community Patch', 'tools'))
import extract, gda, gff3, tlk  # noqa: E402
from erfhash import fnv1_64  # noqa: E402
from gff4 import Gff  # noqa: E402
GAME = os.environ.get('DA2_DIR') or sys.exit('set DA2_DIR to the Dragon Age II folder')
B = os.path.join(ROOT, 'build', 'off')
EXE = os.path.join(ROOT, 'build', 'offline.exe')
fails = 0


def check(ok, what):
    global fails
    fails += not ok
    print('PASS' if ok else 'FAIL', what)


def fresh(name):
    p = os.path.join(B, name)
    shutil.rmtree(p, ignore_errors=True)
    os.makedirs(p)
    return p


def rd(p):
    with open(p, 'rb') as f:
        return f.read()


def run(*a):
    r = subprocess.run([EXE, *a], capture_output=True)
    return r.returncode, r.stdout.decode('utf-8', 'replace').replace('\r', '')


def game_files(name, archives, keep):
    """The game's own files don't change: unpacked once, kept in build/off."""
    p = os.path.join(B, name)
    if not os.path.exists(p + '.done'):
        fresh(name)
        for a in archives:
            pull(a, p, keep)
        open(p + '.done', 'w').close()
    return p, len(os.listdir(p))


def pull(archive, out, keep):
    d, f, es = extract.entries(os.path.join(GAME, archive))
    n = 0
    for name, h, o, c, u in es:
        b = extract.data(d, f, o, c, u)
        ext = keep(b)
        if ext:
            with open(os.path.join(out, '%016x%s' % (h, ext)), 'wb') as g:
                g.write(b)
            n += 1
    return n


def t_tables():
    """every table: byte for byte"""
    (src, n), out = game_files('gda', [r'packages\core\data\2da.rim'], lambda b: '.gda' if b[:20] == gda.MAGIC else None), fresh('gda_o')
    rc, _ = run('roundtrip', src, out)
    check(rc == 0 and n > 800 and all(rd(os.path.join(src, f)) == rd(os.path.join(out, f)) for f in os.listdir(src)), f'{n} tables rewritten byte for byte')


def t_gff():
    """creatures and items: the same tree"""
    (src, n), out = game_files('gff', [r'modules\campaign_base\data\designercreatures.erf', r'packages\core\data\designerresources.rim', r'modules\campaign_base\data\designeritems.erf'],
                                 lambda b: '.' + b[:3].decode().lower() if b[4:8] == b'V3.2' else None), fresh('gff_o')
    rc, _ = run('roundtrip', src, out)
    tree = lambda p: gff3.Gff3(rd(p)).struct(0)
    bad = [f for f in os.listdir(src) if repr(tree(os.path.join(src, f))) != repr(tree(os.path.join(out, f)))]
    check(rc == 0 and n > 500 and not bad, f'{n} creature, item and placeable files rewritten with the same content {bad[:3]}')


def t_text():
    """the talk tables: the same strings"""
    src, out = fresh('tlk'), fresh('tlk_o')
    for f in (r'packages\core\data\talktables\core_en-us.tlk', r'modules\campaign_base\data\talktables\campaign_base_en-us.tlk', r'packages\core\patch\core_ru-ru_p.tlk'):
        shutil.copy(os.path.join(GAME, f), src)
    rc, _ = run('roundtrip', src, out)
    same = [tlk.strings(rd(os.path.join(src, f))) == tlk.strings(rd(os.path.join(out, f))) for f in os.listdir(src)]
    check(rc == 0 and len(same) == 3 and all(same), f'{len(same)} talk tables rewritten with the same strings')


def t_scripts():
    """every script: code unchanged behind the calls, the body's address right"""
    (src, n), out = game_files('ncs', [r'modules\campaign_base\data\designerscripts.erf', r'packages\core\data\designerscripts.rim'],
                                 lambda b: '.ncs' if b[:9] == b'NCS V1.0B' else None), fresh('ncs_o')
    rc, _ = run('roundtrip', src, out)
    bad = []
    for f in os.listdir(src):
        a, b = rd(os.path.join(src, f)), rd(os.path.join(out, f))
        j = 15 if a[13:15] == b'\2\3' else 13
        body = j + struct.unpack_from('>i', a, j + 2)[0]
        grow = len(b) - len(a)
        call = lambda s: bytes.fromhex('0500006c00') + b'\4\x60' + struct.pack('>H', len(s)) + s + bytes.fromhex('3701fffffff80004' '050002cd02' '1b00fffffffc')
        pre, post = call(b'aa_pre.ncs') + call(b'bb_pre.ncs'), call(b'cc_post.ncs')
        k = j + len(pre)
        if not (struct.unpack_from('>I', b, 9)[0] == len(b) and grow == len(pre + post) and b[13:j] == a[13:j] and b[j:k] == pre
                and b[k:k + 2] == b'\x1e\0' and k + struct.unpack_from('>i', b, k + 2)[0] == body + grow and b[k + 6:k + 6 + len(post)] == post
                and b[k + 6 + len(post):] == a[j + 6:]):
            bad.append(f)
    check(rc == 0 and n > 1000 and not bad, f'{n} scripts hooked {bad[:3]}')


def t_merge():
    """the examples, a deliberate conflict, and the Community Patch's own loose files in an override"""
    mods, over, out = fresh('Mods'), fresh('over'), fresh('merged')
    for m in ('Examples/ModA', 'Examples/ModB', 'test/conflict/ZConflict'):
        shutil.copytree(os.path.join(ROOT, m), os.path.join(mods, os.path.basename(m)))
    for m, b in ('ModA', b'one'), ('ModB', b'two'):  # tables and talk tables that are not merged: the loser is named
        for f in 'zz_unknown.gda', 'da2_prc_seb_en-us.tlk':
            with open(os.path.join(mods, m, 'override', f), 'wb') as h:
                h.write(b)
    cp = os.path.join(over, 'DA2 Community Patch')
    shutil.copytree(os.path.join(os.path.dirname(ROOT), 'DA2 Community Patch', 'build', 'release', 'override'), cp)
    rc, log = run('merge', GAME, mods, out, over)
    with open(os.path.join(B, 'merge.log'), 'w', encoding='utf-8') as f:
        f.write(log)
    core = dict(tlk.strings(rd(os.path.join(out, 'core_en-us.tlk'))))
    cploc = dict(tlk.strings(rd(os.path.join(cp, 'core_en-us.tlk'))))
    camp = dict(tlk.strings(rd(os.path.join(out, 'campaign_base_en-us.tlk')))) if os.path.exists(os.path.join(out, 'campaign_base_en-us.tlk')) else {}
    both = {**camp, **core}
    check(both.get(379934) == 'Shield Bash (conflict)' and both.get(6204316, '').startswith('Mod B wrote'), 'text: last mod wins, yield leaves it to Mod B')
    check(all(v == core.get(k) for k, v in cploc.items() if k not in (379934, 6204316)), "text: the Community Patch's strings are all still there")
    cols, rows = gda.load(rd(os.path.join(out, 'abi_aa_mf.gda')))
    ix = {c[0]: i for i, c in enumerate(cols)}
    row = [r for r in rows if r[0] == 101010][0]
    check((row[ix[gda.colhash('Cost')]], row[ix[gda.colhash('Cooldown')]], row[1]) == (5.0, 9.0, 'WARRIOR_WEAPON_AND_SHIELD_BASH'), 'table: cost of Mod A, cooldown of the later mod')
    _, cprows = gda.load(rd(os.path.join(cp, 'abi_aa_cp.gda')))
    left = gda.load(rd(os.path.join(out, 'abi_aa_cp.gda')))[1]
    check(not left and all(any(r == q for q in rows) for r in cprows if r[0] != 101010), "table: the Community Patch's ability rows moved over unchanged")
    m = rd(os.path.join(out, 'module_core.ncs'))
    check(b'moda_module.ncs' in m and rd(os.path.join(cp, 'module_core.ncs'))[60:] in m, "script: hook in the Community Patch's module_core, its code unchanged")
    g = Gff(rd(os.path.join(out, 'plt_qcr000pt_main.plo')))
    comp = {c[13200]: ([(o[13100], o[13101]) for o in c[13502]], [(t[13521], t[13522]) for t in c[13520]]) for c in g.root()[13501]}
    old = Gff(rd(os.path.join(cp, 'plt_qcr000pt_main.plo'))).root()[13501]
    was = {c[13200]: ([(o[13100], o[13101]) for o in c[13502]], [(t[13521], t[13522]) for t in c[13520]]) for c in old}
    QCR, ISA = 'C930F422EBC743F59CEDFAADC7E8FD35', '5FBF48C14DF34B8DBB5D8F9A06FA114F'
    k = len(was[257][0])
    check(comp[257] == (was[257][0] + [(QCR, 3), (ISA, 7)], [(2, 2)] + was[257][1] + [(1, 2), (0, k), (3, 1), (0, k + 1)]), "plot: condition added to the Community Patch's")
    check(comp[900] == ([(QCR, 4)], [(0, 0)]) and all(comp[i] == was[i] for i in was if i != 257), 'plot: new condition, the others unchanged')
    props = [(p['PropertyID'], p['PropertyPower']) for p in gff3.Gff3(rd(os.path.join(out, 'prm000im_frozen_boots.uti'))).struct(0)['PropertiesList']]
    check(props == [(5501, 1.0), (1201, 3.5), (8000, 1.0), (15, 2.0)], f'item: one property changed, one removed, one added {props}')
    want = ['CONFLICT text en-us 379934: ZConflict "Shield Bash (conflict)" wins over ModA', 'CONFLICT table Abilities row 101010 column Cooldown: ZConflict "9" wins over ModB "8"',
            'CONFLICT whole file zz_unknown.gda: ModB wins over ModA', 'CONFLICT whole file da2_prc_seb_en-us.tlk: ModB wins over ModA', 'TEXT en-us 6204316: ZConflict leaves it to ModB', 'MOD 1: Example Mod A 1.0.0', 'SCRIPT rules_core.ncs after: modb_rules, ModB']
    check(all(w in log for w in want) and 'column Cost: ZConflict' not in log, 'log: names the conflicts, and the same value twice is none')
    check(run('merge', GAME, mods, out, over)[1].rsplit('\n', 2)[0] == log.rsplit('\n', 2)[0], 'the same result twice')


def t_pack():
    """what lies in a loose .erf is merged like loose files, and a loose file wins over it"""
    import make_pack
    mods, over = fresh('PackMods'), fresh('pack_over')
    for m in 'ModA', 'ModB':
        shutil.copytree(os.path.join(ROOT, 'Examples', m), os.path.join(mods, m))
    theirs = rd(os.path.join(os.path.dirname(ROOT), 'DA2 Community Patch', 'build', 'release', 'override', 'module_core.ncs'))
    inside = {**make_pack.files(b'in the pack'), 'module_core.ncs': theirs}
    with open(os.path.join(over, 'mft_pack.ncs'), 'wb') as f:
        f.write(b'loose')
    for named in True, False:
        with open(os.path.join(over, 'z.erf'), 'wb') as f:
            f.write(make_pack.erf(inside, named))
        out = fresh('pack_o')
        rc, log = run('merge', GAME, mods, out, over)
        core = dict(tlk.strings(rd(os.path.join(out, 'core_en-us.tlk'))))
        cols, rows = gda.load(rd(os.path.join(out, 'abi_aa_mf.gda')))
        cost = [c[0] for c in cols].index(gda.colhash('Cost'))
        patched = make_pack.abilities(r'\packages\core\patch\patch.erf', 'abi_patch.gda')[1][0]
        got = {r[0]: r[cost] for r in rows if r[0] != patched[0]}
        how = 'pack with names' if named else 'pack without names'
        check((core[379934], core[379935]) == ('Shield Bash (Mod A)', 'Berserk (pack)'), how + ': its text and the mods\' own')
        m = rd(os.path.join(out, 'module_core.ncs'))
        check(b'moda_module.ncs' in m and theirs[60:] in m, how + ': the hook goes around its script')
        if named:
            check(got == {101010: 5.0, 101020: 77.0} and not gda.load(rd(os.path.join(out, 'abi_zz_pack.gda')))[1], how + ': its table rows are merged')
            check([r for r in rows if r[0] == patched[0]] == [patched] and '3 rows, 2 changed cells' in log, how + ': a row from before BioWare\'s patch does not undo it')
            check('CONFLICT table Abilities row 101010 column Cost: ModA "5" wins over override\\z.erf "7"' in log, how + ': the conflict is named')
            check(rd(os.path.join(out, 'mft_pack.ncs')) == b'loose' and 'CONFLICT whole file mft_pack.ncs: override\\mft_pack.ncs wins over override\\z.erf' in log, how + ': a loose file wins')
        else:
            check('z.erf has 1 tables without a name' in log and got == {101010: 5.0}, how + ': the log says what is not merged')
        check(rc == 0 and ' 0 errors' in log and 'z.erf' not in os.listdir(out), how + ': no error')


def t_broken():
    """broken input: every mistake is named, nothing crashes"""
    mods = fresh('Broken')
    bad = {'a_syntax': '{ "name": "x" ', 'b_types': '{"text": {"1": "x"}, "scripts": [{"script": "../x", "pre": "y"}, {"script": "module_core", "pre": "nofile"}], "tables": [{"table": "nope", "id": 1, "set": {}}, {"table": "ABI_", "id": 5555555, "set": {"Cost": 1}}, {"table": "ABI_", "id": 101010, "set": {"Nope": 1, "Cost": "x"}}]}',
           'c_res': '{"text": [{"file": "../../secret.tsv"}, {"strings": {"x": "y"}}], "resources": [{"file": "..\\\\x.uti"}, {"file": "module_core.ncs", "edits": []}, {"file": "prm000im_frozen_boots.uti", "edits": [{"path": "Nope[", "set": 1}, {"path": "", "set": 1}]}], "typo": 1}',
           'd_twice': '{"text": [],\n"text": []}'}
    for k, v in bad.items():
        os.makedirs(os.path.join(mods, k)); open(os.path.join(mods, k, 'mod.json'), 'w').write(v)
    rc, blog = run('merge', GAME, mods, fresh('merged_b'))
    with open(os.path.join(B, 'broken.log'), 'w', encoding='utf-8') as f:
        f.write(blog)
    check('d_twice\\mod.json: line 2: "text" is there twice' in blog, 'broken mods: a part that is there twice')
    check(rc == 0 and blog.count('ERROR') >= 13 and '0 files' in blog, f"broken mods: {blog.count('ERROR')} errors named, nothing merged")


def t_cut():
    """a cut-off file never crashes a reader"""
    src, out = fresh('cut'), fresh('cut_o')
    for name, p in (('a.gda', glob.glob(os.path.join(B, 'gda', '*.gda'))[3]), ('b.uti', glob.glob(os.path.join(B, 'gff', '*.ut*'))[5]), ('c.tlk', os.path.join(B, 'tlk', 'core_ru-ru_p.tlk')), ('d.ncs', glob.glob(os.path.join(B, 'ncs', '*.ncs'))[0])):
        b = rd(p)
        for i in range(0, 40):
            c = bytearray(b[:len(b) * (i % 20 + 1) // 20])
            if i >= 20:
                for q in range(i, len(c), 97): c[q] ^= 0xFF
            open(os.path.join(src, f'{i}_{name}'), 'wb').write(c)
    check(run('roundtrip', src, out)[0] in (0, 1), '160 cut or damaged files, no crash')


def walk(b):
    """Every DoInitAction of a movie as (tag start, [(position, opcode, data)]), with the ends of function bodies checked."""
    q, res = 8 + (5 + (b[8] >> 3) * 4 + 7) // 8 + 4, []
    while q < len(b):
        v = struct.unpack_from('<H', b, q)[0]
        l, hs = v & 63, 2
        if l == 63:
            l, hs = struct.unpack_from('<I', b, q + 2)[0], 6
        if v >> 6 == 59:
            ops, p, end = [], q + hs + 2, q + hs + l
            while p < end:
                n = struct.unpack_from('<H', b, p + 1)[0] if b[p] & 0x80 else 0
                ops.append((p, b[p], b[p + 3:p + 3 + n]))
                p += 3 + n if b[p] & 0x80 else 1
            assert p == end
            res.append((q, ops, end))
        q += hs + l
    assert q == len(b)
    return res


def t_movie():
    """the options screen: two more rows, every jump still lands on the instruction it did before"""
    src, out = fresh('gfx'), fresh('gfx_o')
    for a in ('packages/core/patch/patch.erf', 'packages/core/data/guiexport.erf'):
        d, f, es = extract.entries(os.path.join(GAME, a))
        for name, h, o, c, u in es:
            if h == fnv1_64('optionsmenu.gfx'):
                open(os.path.join(src, a.split('/')[-1] + '.gfx'), 'wb').write(extract.data(d, f, o, c, u))
    rc, log = run('roundtrip', src, out)
    import zlib
    good = 0
    for f in os.listdir(out):
        a, b = rd(os.path.join(src, f)), rd(os.path.join(out, f))
        a = b'GFX' + a[3:8] + zlib.decompress(a[8:])
        x, y = walk(a), walk(b)
        for (q, o1, e1), (r, o2, e2) in zip(x, y):
            new = [i for i, (p, op, d) in enumerate(o2) if op == 0x96 and d[:4] == b'\0MF_']
            skip = {k for i in new for k in (i, i + 1, i + 2)}
            kept = [o for i, o in enumerate(o2) if i not in skip]
            old = {p: i for i, (p, _, _) in enumerate(o1)}; old[e1] = len(o1)
            pos = {p: i for i, (p, _, _) in enumerate(kept)}; pos[e2] = len(kept)
            for i in new:  # a jump to right behind the old call may land on the first new row
                pos.setdefault(o2[i][0], len([1 for k in range(i) if k not in skip]))
            assert len(kept) == len(o1)
            for (p, op, d), (p2, op2, d2) in zip(o1, kept):
                assert op == op2
                size = 3 + len(d)
                if op in (0x99, 0x9D):
                    assert old[p + size + struct.unpack('<h', d)[0]] == pos[p2 + size + struct.unpack('<h', d2)[0]]
                elif op in (0x9B, 0x8E):
                    assert d[:-2] == d2[:-2] and old[p + size + struct.unpack('<H', d[-2:])[0]] == pos[p2 + size + struct.unpack('<H', d2[-2:])[0]]
                else:
                    assert d == d2
            good += len(new)
    check(rc == 0 and good == 4, f'options screen: rows added in both copies ({good}), all jumps right')


def t_files():
    """the file hooks in a process of their own, which ends like a crash"""
    d = fresh('files'); os.makedirs(d, exist_ok=True)
    r = subprocess.run([os.path.join(ROOT, 'build', 'vfs.exe'), d], capture_output=True, text=True)
    print(r.stdout, end='')
    check(r.returncode == 0 and r.stdout.count('PASS') == 14 and not os.listdir(os.path.join(d, 'game', '_cache')), 'file hooks, and nothing is left in the cache after a crash')


PARTS = ['files', 'movie', 'tables', 'gff', 'text', 'scripts', 'merge', 'pack', 'broken']
if len(sys.argv) > 1:
    for part in sys.argv[1:]:
        globals()['t_' + part]()
    sys.exit(fails != 0)
os.makedirs(B, exist_ok=True)
runs = [subprocess.Popen([sys.executable, __file__, p], stdout=subprocess.PIPE, stderr=subprocess.STDOUT) for p in PARTS]
texts = [r.communicate()[0].decode('utf-8', 'replace') for r in runs]
print(''.join(texts), end='', flush=True)
last = subprocess.run([sys.executable, __file__, 'cut']).returncode  # takes its files from the others
print('failed parts:', sum(r.returncode != 0 for r in runs) + (last != 0))
sys.exit(last or any(r.returncode for r in runs))
