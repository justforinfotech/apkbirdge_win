"""Private checkpoint: bounded, read-only APK structure and binary manifest metadata.
No extraction, signature/permission bypass, code loading, renderer or runtime.
"""
import json, re, struct, sys, zipfile
from pathlib import Path

SINGLE = 64 * 1024 * 1024
MANIFEST = 512 * 1024
ANDROID = 'http://schemas.android.com/apk/res/android'

class Unsupported(ValueError): pass

def binary_manifest(raw):
    def val(fmt, off):
        return struct.unpack_from('<'+fmt,raw,off)
    typ, head, length = val('HHI',0)
    if (typ,head,length)!=(3,8,len(raw)): raise Unsupported('not Android binary XML')
    strings, stack, results = [], [], []
    package = None
    def txt(i):
        if i == 0xffffffff: return None
        if i >= len(strings): raise Unsupported('invalid XML string reference')
        return strings[i]
    at = head
    while at < length:
        typ, h, n = val('HHI',at)
        end = at+n
        if h<8 or n<h or end>length: raise Unsupported('invalid XML chunk')
        if typ==1:
            if h<28 or strings: raise Unsupported('invalid pool')
            count, _, flags, base, _ = val('IIIII',at+8)
            if count>16384 or h+4*count>base or base>n: raise Unsupported('invalid pool bounds')
            utf8=bool(flags&0x100)
            def take(p,k):
                if p+k>end: raise Unsupported('invalid pool string')
                return raw[p:p+k],p+k
            def size(p):
                a,p=take(p,1 if utf8 else 2)
                a=int.from_bytes(a,'little'); high=128 if utf8 else 32768
                if a&high:
                    b,p=take(p,1 if utf8 else 2)
                    a=((a&(high-1))<<(8 if utf8 else 16))+int.from_bytes(b,'little')
                return a,p
            for i in range(count):
                (off,) = val('I',at+h+4*i)
                chars,p=size(at+base+off)
                count_bytes,p=size(p) if utf8 else (chars*2,p)
                if count_bytes>8192: raise Unsupported('overlong XML string')
                b,p=take(p,count_bytes)
                term,_=take(p,1 if utf8 else 2)
                if any(term): raise Unsupported('unterminated XML string')
                strings.append(b.decode('utf-8' if utf8 else 'utf-16-le'))
        if typ in (0x102,0x103):
            if h<16 or at+h+8>end: raise Unsupported('invalid element')
            ns, ix=val('II',at+h); tag=txt(ix)
            if typ==0x103:
                if not stack or stack[-1][0] != (ns,tag): raise Unsupported('unbalanced manifest')
                _, detail=stack.pop()
                if tag=='intent-filter' and len(stack)==3 and stack[-1][0][1] in ('activity','activity-alias'):
                    if detail.get('main') and detail.get('launcher') and stack[-1][1].get('name'):
                        results.append(stack[-1][1]['name'])
            else:
                if len(stack)>=48 or at+h+20>end: raise Unsupported('invalid manifest depth')
                ast,asz,cnt=val('HHH',at+h+8)
                off=at+h+ast
                if ast<20 or asz<20 or cnt>128 or off+asz*cnt>end: raise Unsupported('invalid attributes')
                attrs={}
                for j in range(cnt):
                    a,b,c=val('III',off+asz*j)
                    t, data=val('BI',off+asz*j+15)
                    key=txt(a),txt(b)
                    if key in attrs: raise Unsupported('duplicate attribute')
                    attrs[key]=txt(c) if c!=0xffffffff else txt(data) if t==3 else None
                name=attrs.get((ANDROID,'name'))
                if not stack:
                    if package is not None or tag!='manifest': raise Unsupported('invalid manifest root')
                    package=attrs.get((None,'package'))
                    if not package or not re.fullmatch(r'[A-Za-z_][A-Za-z_0-9]*(\.[A-Za-z_][A-Za-z_0-9]*)+',package):
                        raise Unsupported('invalid package name')
                parents=[node[0][1] for node in stack]
                if len(parents)==4 and parents[:2]==['manifest','application'] and parents[3]=='intent-filter':
                    if parents[2] in ('activity','activity-alias'):
                        if tag=='action' and name=='android.intent.action.MAIN': stack[-1][1]['main']=True
                        if tag=='category' and name=='android.intent.category.LAUNCHER': stack[-1][1]['launcher']=True
                stack.append(((ns,tag),{'name':name}))
        at=end
    if stack or not package: raise Unsupported('incomplete manifest')
    return package, sorted({package+x if x.startswith('.') else x if '.' in x else package+'.'+x for x in results})

def inspect(p):
    with p.open('rb') as stream:
        stream.seek(0,2)
        if not 0 < stream.tell() <= SINGLE: raise Unsupported('outside diagnostic file limit')
        stream.seek(0)
        with zipfile.ZipFile(stream) as z:
            entries=z.infolist()
            names=[i.filename for i in entries]
            if len(names)>4096 or len(set(names))!=len(names): raise Unsupported('too many entries or duplicate names')
            m=z.getinfo('AndroidManifest.xml')
            if not 0 < m.file_size <= MANIFEST or m.compress_type not in (zipfile.ZIP_STORED,zipfile.ZIP_DEFLATED):
                raise Unsupported('manifest outside diagnostic limits')
            with z.open(m) as f: raw=f.read(MANIFEST+1)
            pkg, activities=binary_manifest(raw)
    return {'package':pkg,'launcher_candidates':activities,
            'dex_entries':sorted(n for n in names if re.fullmatch(r'classes(?:[2-9]|[1-9][0-9]+)?\.dex',n)),
            'native_code_present':any(n.startswith('lib/') and n.endswith('.so') for n in names),
            'resource_table_present':'resources.arsc' in names,
            'status':'metadata only; not a compatibility or safety verdict'}

if __name__=='__main__':
    try: print(json.dumps(inspect(Path(sys.argv[1])),ensure_ascii=True))
    except (ValueError,struct.error,UnicodeError,KeyError,OSError,NotImplementedError,RuntimeError,zipfile.BadZipFile) as e:
        print('Cannot inspect this APK:', type(e).__name__,file=sys.stderr); sys.exit(2)
