"""Private bounded admission and program preparation. No execution."""
from pathlib import Path
from owned_admission import admit,Unsupported
from owned_engine_lab import Lab
from owned_layoutlib_input import write_apk_resources
from owned_program_pack import pack_owned
import argparse

def stage(a,d):
    (d/'program.bin').write_bytes(pack_owned(a))
    lab=Lab.from_owned(a)
    with lab.host.z:
        lines=[a.package]
        for k,r in lab.host.table.items():
            if r['type']=='id':lines.append(f'id:{r["name"]}={k}')
            if r['type']=='layout':
                xml=write_apk_resources(a,d,k)
                lines.append(f'layout:{k}={xml.name}')
    (d/'manifest.txt').write_text('\n'.join(lines)+'\n',encoding='utf-8')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('apk',type=Path);p.add_argument('output',type=Path)
    p.add_argument('java',type=Path);p.add_argument('verifier_classpath')
    a=p.parse_args()
    try:
        identity=admit(a.apk,(a.java,'-Xmx96m','-cp',a.verifier_classpath,'OwnedApkSig'),adapter=True)
        stage(identity,a.output)
    except Unsupported as e:p.exit(3,f'Not admitted as a project-owned fixture: {e}\n')
