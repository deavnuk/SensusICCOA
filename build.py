"""Builds SensusICCOA and, if a copy of SPAppstore's repo-tool.py is beside this folder, the
Homebrew repository too. Needs ziglang for the unit's programs; nothing else.

  python build.py test       the core on this computer, once per file under tests/
  python build.py probe      out/package-probe: the probe, a package of its own
  python build.py app        out/package-app: the app (when it is written)
  python build.py package    both packages, and out/repo: the Homebrew repository
  python build.py repo       out/repo only, from the packages that are there

A package is the app folder as it sits on the unit: ManifestFile.ini at the top, next to the
program, the icons and store.json. Homebrew installs exactly that."""
from pathlib import Path
import glob
import os
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parent
os.chdir(root)
out = root / 'out'
out.mkdir(exist_ok=True)
ihu = root / 'ihu'
sys.path.insert(0, str(ihu))
import manifest  # noqa: E402  (ihu/manifest.py, the unit's own layout)

CORE = root / 'core'
SRC = root / 'src'
LICENCE = ['LICENSE.txt', 'NOTICE.txt']
REPO_TOOL = root / 'tools' / 'repo-tool.py'


def conf(name):
    return manifest.read_conf(str(root / name))


def make_compiler():
    """the unit's compiler and its coredll imports; needs ziglang"""
    import toolchain
    o = out / 'ce'
    o.mkdir(exist_ok=True)
    tc = toolchain.Ihu(str(ihu / 'openihu'), str(o))
    tc.imports('coredll', [str(ihu / 'openihu' / 'spec' / 'coredll.spec'), str(ihu / 'coredll_auto.spec')])
    tc.cxx_imports('qt', str(root / 'host_qt.imports'))
    tc.cflags.append('-ffile-prefix-map=%s=.' % root)
    tc.cflags += ['-I', str(CORE), '-I', str(ihu / 'libc'), '-I', str(root)]
    return tc


def compile_link(tc, name, sources):
    objs = []
    for f in sources:
        obj = tc.out and Path(tc.out) / (Path(f).stem + '.o')
        subprocess.check_call(tc.cc + tc.cflags + ['-Wall', '-Wextra', '-c', str(f), '-o', str(obj)])
        objs.append(str(obj))
    return tc.link(name, objs, ['coredll'])


def icons_into(folder):
    """the four launcher icons, drawn by tools/icons.py"""
    subprocess.check_call([sys.executable, str(root / 'tools' / 'icons.py'), str(folder)])


def pack(folder, conf_name, exe_paths, extras=()):
    """one package: the manifest, the icons, the programs, the licence, store.json"""
    sig = conf(conf_name)
    sig['_conf'] = conf_name
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    for f in exe_paths:
        shutil.copy(f, folder)
    icons_into(folder)
    for f in list(LICENCE) + list(extras):
        src = root / f
        if src.is_file():
            shutil.copy(src, folder)
    subprocess.check_call([sys.executable, str(root / 'tools' / 'ihu-manifest.py'),
                           str(root / sig['_conf']), str(folder)])
    print('package %s: %s' % (folder.name, sig['ApplicationName']))


def probe():
    """out/package-probe: the probe that asks what the unit's USB driver lets be sent"""
    sig = conf('app-probe.conf')
    tc = make_compiler()
    exe = compile_link(tc, sig['ViewProcess'], [SRC / 'probe.c', CORE / 'iccoa_common.c'])
    folder = out / 'package-probe'
    pack(folder, 'app-probe.conf', [exe])
    return folder


def app():
    """out/package-app: the screen (src/main.cpp) with the QML page and the core beside it"""
    sig = conf('app.conf')
    tc = make_compiler()
    obj = out / 'main.o'
    subprocess.check_call(tc.cxx + tc.cflags + tc.cxxflags +
                          ['-Wall', '-c', str(SRC / 'main.cpp'), '-o', str(obj)])
    exe = tc.link(sig['ViewProcess'], [str(obj)], ['coredll', 'qt'])
    folder = out / 'package-app'
    pack(folder, 'app.conf', [exe])
    shutil.copytree(root / 'qml', folder / 'qml')
    return folder


def test():
    """the core on this computer: every tests/test_*.c, one program each"""
    o = out / 'host'
    o.mkdir(parents=True, exist_ok=True)
    bad = 0
    for t in sorted(glob.glob(str(root / 'tests' / 'test_*.c'))):
        exe = o / (Path(t).stem + '.exe')
        cmd = ['cc', '-std=c11', '-Wall', '-Wextra', '-O1', '-I', str(CORE), '-o', str(exe), t] + \
              sorted(glob.glob(str(CORE / '*.c')))
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode:
            print(r.stdout + r.stderr)
            sys.exit('cannot build %s' % Path(t).name)
        if r.stderr.strip():
            print(r.stderr.strip())
        r = subprocess.run([str(exe)], capture_output=True, text=True)
        print(r.stdout.strip())
        bad |= r.returncode
    if not bad:
        print('all of the core is good')
    return bad


def repo():
    """the Homebrew repository: spappstore.json and packages/ in this folder, so that the
    unit adds it as `<user>/SensusICCOA`

    Needs SPAppstore's tools/repo-tool.py, looked for beside this folder or given in
    REPO_TOOL. Without it the packages are still built and the repository is left as it was."""
    tool = Path(os.environ.get('REPO_TOOL', str(REPO_TOOL)))
    if not tool.is_file():
        print('no repo-tool.py: the Homebrew repository is not made (set REPO_TOOL to one)')
        return None
    r = root
    if not (r / 'spappstore.json').is_file():
        subprocess.check_call([sys.executable, str(tool), 'init', str(r), '--name', 'SensusICCOA'])
    for folder in ('package-app', 'package-probe'):
        f = out / folder
        if not f.is_dir():
            continue
        sig = conf('app.conf' if folder == 'package-app' else 'app-probe.conf')
        subprocess.check_call([sys.executable, str(tool), 'add', str(r), str(f),
                               '--version', sig['VersionName'], '--ihu', ','.join(sig['IHU'].split())])
    subprocess.check_call([sys.executable, str(tool), 'check', str(r)])
    print('repository: %s (add it on the unit as <you>/SensusICCOA)' % r)
    return r


if __name__ == '__main__':
    a = sys.argv[1:]
    if a == ['test']:
        sys.exit(test())
    if a == ['probe']:
        probe()
    elif a == ['app']:
        app()
    elif a == ['package']:
        probe()
        app()
        repo()
    elif a == ['repo']:
        repo()
    else:
        sys.exit(__doc__)
