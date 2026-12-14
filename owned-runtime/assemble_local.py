"""Assemble an owned-only evaluation folder from pre-obtained, exact local inputs.

Does not fetch, run, distribute or license any dependency. The result is not a release.
"""
from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path
import shutil
import subprocess
import zipfile

PINS = {
    'layoutlib.jar':'f0c612d53668e51e747c6ebf254f0e3ee75189af5af5ba17640e7c409f92aefb',
    'layoutlib-api.jar':'3c9064c3c3ab0e73f3a5953d1c11c57dbf57a3297957c1d7d460c92e14cf34b2',
    'common.jar':'d7ce03f7ae4a8b7ad17d5fb61a3beac15c73aff818eac51dedf8e35c204162f3',
    'sdk-common.jar':'f38eba4bbfb6d541dc8c2be38c31e7389d0acdc354b234f258b6ee89e8ddce6d',
    'kxml2.jar':'f264dd9f79a1fde10ce5ecc53221eff24be4c9331c830b7d52f2f08a7b633de2',
    'guava.jar':'bd7fa227591fb8509677d0d1122cf95158f3b8a9f45653f58281d879f6dc48c5',
    'trove.jar':'c5fd725bffab51846bf3c77db1383c60aaaebfe1b7fe2f00d23fe1b7df0a439d',
    'layoutlib-runtime-win.jar':'f4f70c7a9c5d6ef1356c5d6d5e7b47fb03e3fbb5a10286f1fe36dcd2930f5b44',
    'layoutlib-resources.jar':'bdc945efda1e0e0b4c03ef2b591e1c4a7d8f61e83b2fd5d1e8f02c5e2c6d40e1',
    'OpenJDK17U-jre_x64_windows_hotspot_17.0.17_10.zip':'bd17db1cc08b3a8a98cedc7b8b8a203f683793be65a9ffbe4ceaacde71fc2b6b',
    'python-3.13.13-embed-amd64.zip':'8766a8775746235e23cf5aee5027ab1060bb981d93110577adcf3508aa0cbd55',
    'apksig-8.7.3.jar':'c070ed1394629d74641aa0906f60b2ffa1ee77e6366a1f93437f59717b1aeb89',
}
LIBS=tuple(PINS)[:7]
PREP=('prepare_owned_win','owned_admission','owned_engine_lab','owned_layoutlib_input',
      'owned_program_pack','preflight','dex_engine','resources','layouts')
EXECUTABLES=('APKBridge-private.exe','OwnedSelectedHost-restricted.exe')
ROOT=Path(__file__).resolve().parent


def sha(path):
    h=sha256()
    with path.open('rb') as f:
        for block in iter(lambda:f.read(1024*1024),b''):h.update(block)
    return h.hexdigest()


def assemble(build, deps, dest, javac):
    if dest.exists():raise FileExistsError(dest)
    for name,pin in PINS.items():
        if sha(deps/name)!=pin:raise ValueError(f'Unexpected input bytes: {name}')
    for name in EXECUTABLES:
        if not (build/name).is_file():raise FileNotFoundError(build/name)
    dest.mkdir()
    try:
        for name in ('app','prep','lib','verifier','notices'):(dest/name).mkdir()
        for name in LIBS:shutil.copy2(deps/name,dest/'lib')
        shutil.copy2(deps/'apksig-8.7.3.jar',dest/'verifier')
        shutil.copy2(ROOT/'DEPENDENCIES.md',dest/'notices')
        for source,folder in (('OpenJDK17U-jre_x64_windows_hotspot_17.0.17_10.zip','jre-extract'),
            ('python-3.13.13-embed-amd64.zip','python'),('layoutlib-runtime-win.jar','win-runtime'),
            ('layoutlib-resources.jar','platform-layout')):
            with zipfile.ZipFile(deps/source) as z:z.extractall(dest/folder)
        jre,=(dest/'jre-extract').iterdir()
        jre.rename(dest/'jre');(dest/'jre-extract').rmdir()
        pth=dest/'python/python313._pth';pth.write_text(pth.read_text(encoding='utf-8')+'\n..\\prep\n',encoding='utf-8')
        for name in PREP:shutil.copy2(ROOT/(name+'.py'),dest/'prep')
        for name in EXECUTABLES:shutil.copy2(build/name,dest)
        import os
        classpath=os.pathsep.join(str(deps/name) for name in (*LIBS,'apksig-8.7.3.jar'))
        subprocess.run([str(javac),'-cp',classpath,'-d',str(dest/'app'),
                        *map(str,sorted((ROOT/'java').glob('*.java')))],check=True,timeout=40)
        if not (dest/'platform-layout/res').is_dir():raise ValueError('resource archive layout')
        hashes=[f'{sha(p)}  {p.relative_to(dest).as_posix()}\n' for p in sorted(dest.rglob('*')) if p.is_file()]
        (dest/'SHA256SUMS.txt').write_text(''.join(hashes),encoding='utf-8')
        print('Local owned-only evaluation folder assembled; not cleared for distribution.')
    except BaseException:
        shutil.rmtree(dest);raise


if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    for flag in ('build','deps','dest','javac'):p.add_argument('--'+flag,type=Path,required=True)
    a=p.parse_args()
    assemble(*(getattr(a,k).resolve() for k in ('build','deps','dest','javac')))
