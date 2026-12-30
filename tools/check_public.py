"""Checks that nothing private or of the game is in the repository or in a release archive.
Usage: py tools/check_public.py [--staged] [archive.zip ...]
Without --staged: every version of every file in the whole git history, and the commits' names and texts."""
import io, os, re, subprocess, sys, zipfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BAD_EXT = set('.erf .rim .rimp .gda .tlk .utc .uti .utp .plo .cnv .gfx .ldf .asm .xnb .das .dll .exe .pdb .dmp .zip .7z .rar .log .bmp .ncs'.split())
# by content too, in case one was renamed: archives, resources, scripts, programs, Flash, zip, 7z
MAGIC = [b'GFF V', b'E\0R\0F\0', b'ERF V', b'NCS V', b'MZ', b'CFX', b'CWS', b'GFX', b'XNB', b'PK\3\4', b'7z\xbc\xaf']
GFF3 = re.compile(rb'\A[A-Z]{3} V3\.2')
# an absolute path with a folder name in it; C:\Program Files and C:\Windows are the same everywhere
PATH = re.compile(r'(?<![A-Za-z0-9])[A-Za-z]:[\\/]{1,2}(?!Program Files|Windows)[A-Za-z][\w .-]*[\\/]|/(?:home|Users)/\w+')
MAIL = re.compile(r'[\w.+-]+@[\w-]+(?:\.[\w-]+)*\.[a-z]{2,}', re.I)
OK_MAIL = re.compile(r'@users\.noreply\.github\.com$', re.I)
USER = os.environ.get('USERNAME') or os.environ.get('USER') or ''
# the only compiled files a release holds: the loader, and the example scripts whose source lies beside them
RELEASE = re.compile(r'(\A|/)bin_ship/winmm\.dll\Z|(\A|/)(Examples|Mods)/Mod[AB]/override/mod[ab]_\w+\.ncs\Z')
problems = []


def git(*a, data=None):
    return subprocess.run(['git', '-C', ROOT, *a], input=data, capture_output=True, check=True).stdout


def look(where, name, b, release=False):
    ours = release and RELEASE.search(name)
    if not ours:
        if os.path.splitext(name)[1].lower() in BAD_EXT:
            problems.append(f'{where}: {name}: a file of this kind')
        if GFF3.match(b) or any(b.startswith(m) for m in MAGIC):
            problems.append(f'{where}: {name}: starts like a game file, a program or an archive')
    third = name.startswith('third_party/')  # their authors' addresses stay
    for text in (b.decode('latin-1'), b.replace(b'\0', b'').decode('latin-1') if ours else ''):
        if m := PATH.search(text):
            if not third:
                problems.append(f'{where}: {name}: local path {m[0]!r}')
        if len(USER) > 3 and USER.lower() in text.lower():
            problems.append(f'{where}: {name}: the name of this PC\'s user')
        for m in MAIL.findall(text):
            if not third and not ours and not OK_MAIL.search(m):
                problems.append(f'{where}: {name}: address {m}')


args = sys.argv[1:]
if '--staged' in args:
    names = [n for n in git('diff', '--cached', '--name-only', '--diff-filter=d', '-z').decode().split('\0') if n]
    for n in names:
        look('staged', n, git('show', ':' + n))
    print(len(names), 'staged files')
else:
    objects = [l.split(' ', 1) for l in git('rev-list', '--all', '--objects').decode().splitlines()]
    named = [(o[0], o[1]) for o in objects if len(o) == 2 and o[1]]
    out = io.BytesIO(git('cat-file', '--batch', data='\n'.join(h for h, _ in named).encode() + b'\n'))
    blobs = 0
    for h, n in named:
        _, kind, size = out.readline().split()
        b = out.read(int(size)); out.read(1)
        if kind == b'blob':
            look(h[:8], n, b); blobs += 1
    log = git('log', '--all', '--format=%an <%ae>%n%cn <%ce>%n%B').decode('utf-8', 'replace')
    look('commits', 'log', log.encode())
    if re.search(r'co-authored-by', log, re.I):
        problems.append('commits: a co-author line')
    print(blobs, 'file versions in', len(git('rev-list', '--all').split()), 'commits')
for z in args:
    if z != '--staged':
        with zipfile.ZipFile(z) as f:
            for i in f.infolist():
                look(os.path.basename(z), i.filename, f.read(i), True)
            license = [n for n in f.namelist() if os.path.basename(n).startswith('LICENSE')]
            with open(os.path.join(ROOT, 'LICENSE'), 'rb') as own:
                want = own.read().replace(b'\r', b'')
            if not any(f.read(n).replace(b'\r', b'') == want + b'\nAI modification and training: ask me first.\n' for n in license):
                problems.append(f'{z}: no LICENSE with the line about AI')
            print(len(f.namelist()), 'files in', os.path.basename(z))
print('\n'.join(problems) or 'clean')
sys.exit(bool(problems))
