"""Reconstruct only the pinned owned fixture's layout and strings for Layoutlib.

Stock view/theme rendering is in Layoutlib. No app class, DEX, or native code
from the APK is handed to the renderer. All unsupported attributes fail closed.
"""
import re
import sys
import xml.etree.ElementTree as ET
from zipfile import ZipFile
from io import BytesIO
from pathlib import Path
from layouts import layout, read_member, ANDROID
from resources import parse, resolve, CAP
from owned_admission import admit, Unsupported

ET.register_namespace('android', ANDROID)
NODES = {'LinearLayout', 'TextView', 'Button'}
DIMEN = {'layout_width', 'layout_height', 'padding', 'textSize'}
SIZES = {0xffffffff: 'match_parent', 0xfffffffe: 'wrap_content'}
COLOR = {'background', 'textColor'}
ROOT_ATTRIBUTES = {'orientation', 'background', 'padding', 'layout_width', 'layout_height'}
CHILD_ATTRIBUTES = {'id', 'text', 'textColor', 'textSize', 'layout_width', 'layout_height'}


def write_apk_resources(verified, out, layout_id=None):
    with ZipFile(BytesIO(verified.apk_bytes)) as zip_file:
        with zip_file.open('resources.arsc') as f:
            table = parse(f.read(CAP+1))
        matches = [key for key, row in table.items() if row['type']=='layout' and (layout_id is None or key==layout_id)]
        if len(matches) != 1:
            raise Unsupported('unexpected layout identity')
        typ, filename = resolve(table,matches[0])
        if typ != 3 or not re.fullmatch(r'res/layout/[a-z0-9_]+\.xml', filename):
            raise Unsupported('unexpected layout filename')
        original = layout(read_member(zip_file, zip_file.getinfo(filename)))
    string_list = ET.Element('resources')
    for rid, r in table.items():
        if r['type'] == 'string':
            t,s = resolve(table, rid)
            if t != 3 or not re.fullmatch(r'[a-z0-9_]+',r['name']):
                raise Unsupported('invalid fixture string')
            ET.SubElement(string_list,'string',{'name':r['name']}).text=s
    def attr(a):
        name, typ = a['name'], a['type']
        v = int(a['data'], 16) if a['data'] else None
        if name == 'orientation' and typ == 16 and v in (0,1):
            return ('horizontal','vertical')[v]
        if name in DIMEN:
            if typ == 16 and name in ('layout_width','layout_height') and v in SIZES:
                return SIZES[v]
            if typ == 5 and 0 < v >> 8 <= 128 and v & 0xff == (2 if name=='textSize' else 1):
                return str(v >> 8) + ('sp' if name=='textSize' else 'dp')
        if name in COLOR and typ in (28,29):
            return f'#{v:08x}'
        if name in ('text','id') and typ == 1:
            row=table.get(v)
            expected='string' if name=='text' else 'id'
            if row and row['type']==expected and re.fullmatch(r'[a-z0-9_]+',row['name']):
                return ('@string/' if name=='text' else '@+id/') + row['name']
        if name=='text' and typ==3 and a['value'] is not None:
            return a['value']
        raise Unsupported('unsupported attribute on owned layout')
    def node(n, depth=0):
        if n['namespace'] or n['tag'] not in NODES or (n['tag']=='LinearLayout') != (depth==0) or depth>1:
            raise Unsupported('unsupported widget')
        x=ET.Element(n['tag']); allowed=CHILD_ATTRIBUTES if depth else ROOT_ATTRIBUTES
        for a in n['attributes']:
            if a['namespace']!=ANDROID or a['name'] not in allowed:
                raise Unsupported('unsupported attribute name')
            x.set('{'+ANDROID+'}'+a['name'],attr(a))
        for child in n['children']:
            x.append(node(child,depth+1))
        return x
    (out/'values').mkdir(parents=True,exist_ok=True)
    (out/'layout').mkdir(exist_ok=True)
    ET.ElementTree(string_list).write(out/'values/strings.xml',encoding='utf-8',xml_declaration=True)
    output=out/'layout'/filename.rsplit('/',1)[-1]
    ET.ElementTree(node(original)).write(output,encoding='utf-8',xml_declaration=True)
    return output


if __name__=='__main__':
    if len(sys.argv)!=4:
        raise SystemExit('Usage: owned_layoutlib_input.py owned.apk /path/to/apksigner /path/to/output')
    write_apk_resources(admit(Path(sys.argv[1]),Path(sys.argv[2])),Path(sys.argv[3]))
