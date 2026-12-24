"""link.py <out> <main.cpp> <link command>, inside view.sh: Kodi as the build links it, with another main()"""
import json, re, shlex, subprocess as sp, sys
out, src, link = sys.argv[1:4]
db = json.load(open('compile_commands.json'))


def command(file):
    return next(shlex.split(c['command']) for c in db if c['file'].endswith(file))


c = next(c for c in db if c['file'].endswith('/platform/posix/main.cpp'))
a = shlex.split(c['command'])
# (hostmain.cpp has a renderer in it, main.cpp has not: the folders that the renderers look in)
a += [x for x in command('/LinuxRendererGLES.cpp') if x.startswith('-I') and x not in a]
if 'ccache' in a[0]:
    a = a[1:]
i = a.index('-o'); del a[i:i + 2]
a = [x for x in a if x not in ('-c', c['file']) and not x.startswith('-flto')]
obj = out + '.main.o'
r = sp.run(a + ['-O1', '-w', '-c', src, '-o', obj], capture_output=True, text=True)
if r.returncode:
    print('\n'.join(l for l in r.stderr.splitlines() if 'error' in l)[:3000]); sys.exit(1)
l = open(link).read()
n = re.sub(r'\S*posix/main\.cpp\.o', obj, l, count=1).replace(' -o kodi.bin ', f' -o {out} ')
assert n != l and f' -o {out} ' in n
n = n.replace('-flto=24', '-flto=6').replace(' -s ', ' ')
r = sp.run(n, shell=True, capture_output=True, text=True)
print('link', r.returncode, r.stderr[-3000:] if r.returncode else '')
sys.exit(r.returncode != 0)
