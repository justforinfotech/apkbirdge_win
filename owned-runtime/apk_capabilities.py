"""Generic read-only inspection; this module never grants permission to execute."""
import argparse
from io import BytesIO
import json
from pathlib import Path
from zipfile import ZipFile, BadZipFile
from struct import error as StructError
import re
from preflight import binary_manifest, Unsupported, MANIFEST
from dex_engine import Dex, Unsupported as DexUnsupported
from resources import parse, CAP

ARCHIVE_LIMIT=16*1024*1024

def inspect_path(path):
    info={'execution':'not evaluated or authorized','candidate':False,'static_reasons':[]}
    reasons=info['static_reasons']
    try:
        with Path(path).open('rb') as src:data=src.read(ARCHIVE_LIMIT+1)
        if not 0<len(data)<=ARCHIVE_LIMIT:raise Unsupported('archive size outside inspection limits')
        with ZipFile(BytesIO(data)) as z:
            items=z.infolist();names={i.filename for i in items}
            if len(items)>4096 or len(items)!=len(names):raise Unsupported('archive entry limit or duplicate names')
            def read(name,limit):
                i=z.getinfo(name)
                if not 0<i.file_size<=limit:raise Unsupported('member outside size limit')
                with z.open(i) as f:return f.read(limit+1)
            package, launchers=binary_manifest(read('AndroidManifest.xml',MANIFEST))
            info.update(package=package,launcher_candidates=launchers)
            if len(launchers)!=1:reasons.append('requires one launcher Activity')
            if any(n.startswith('lib/') and n.endswith('.so') for n in names):reasons.append('native libraries/JNI not supported')
            dex={n for n in names if re.fullmatch(r'classes(?:[0-9]+)?\.dex',n)}
            if dex!={'classes.dex'}:reasons.append('requires exactly one primary DEX')
            else:
                try:
                    d=Dex(read('classes.dex',65536))
                    if len(launchers)==1 and 'L'+launchers[0].replace('.','/')+';' not in d.classes:
                        reasons.append('launcher not found in primary DEX (aliases unresolved)')
                except (DexUnsupported,Unsupported) as e:reasons.append(str(e))
            if 'resources.arsc' not in names:reasons.append('requires a compiled resource table for this UI subset')
            else:
                try:
                    table=parse(read('resources.arsc',CAP))
                    if not any(row['type']=='layout' for row in table.values()):reasons.append('no supported compiled XML layout found')
                except Unsupported as e:reasons.append(str(e))
    except (OSError,BadZipFile,Unsupported,KeyError,UnicodeError,StructError,RuntimeError,NotImplementedError) as e:
        reasons.append(f'could not inspect package: {e}')
    info['candidate']=not reasons
    return info

if __name__=='__main__':
    p=argparse.ArgumentParser(description='Inspect an APK without executing it. A candidate is not a compatibility or safety verdict.')
    p.add_argument('apk',type=Path)
    print(json.dumps(inspect_path(p.parse_args().apk),ensure_ascii=False))
