"""Offline layout metadata. No extraction, rendering, DEX or Android runtime."""
import re, struct, zipfile
from preflight import Unsupported, SINGLE

MEMBER=512*1024
MAX_LAYOUTS=64
MAX_NODES=2048
ANDROID='http://schemas.android.com/apk/res/android'

def read_member(z,entry):
    if not 0<entry.file_size<=MEMBER or entry.compress_type not in (zipfile.ZIP_STORED,zipfile.ZIP_DEFLATED):
        raise Unsupported('member outside metadata limits')
    with z.open(entry) as f: data=f.read(MEMBER+1)
    if len(data)!=entry.file_size: raise Unsupported('incorrect member size')
    return data

def layout(raw):
    def u(fmt,p,end):
        n=struct.calcsize('<'+fmt)
        if p<0 or p+n>end: raise Unsupported('layout field outside chunk')
        return struct.unpack_from('<'+fmt,raw,p)
    n=len(raw)
    if u('HHI',0,n)!=(3,8,n): raise Unsupported('not binary android XML')
    stack=[]; roots=[]; pool=None; ids=[]; nodes=0; off=8
    def string(idx):
        if idx==0xffffffff:return None
        if pool is None or idx>=len(pool):raise Unsupported('unknown string reference')
        return pool[idx]
    while off<n:
        typ,h,sz=u('HHI',off,n); end=off+sz
        if h<8 or sz<h or end>n:raise Unsupported('invalid chunk bounds')
        if typ==1:
            if h<28 or pool is not None:raise Unsupported('invalid string pool')
            cnt,styles,flags,start,style_start=u('IIIII',off+8,off+h)
            if cnt>16384 or styles>16384 or h+4*(cnt+styles)>start or start>sz:
                raise Unsupported('invalid string table')
            if style_start and not start<=style_start<=sz:raise Unsupported('invalid style table')
            datalimit=off+(style_start or sz); utf8=bool(flags&0x100)
            def quantity(p):
                fmt,width,top=('B',1,128) if utf8 else ('H',2,32768)
                (a,)=u(fmt,p,datalimit); p+=width
                if a&top:
                    (b,)=u(fmt,p,datalimit);p+=width;a=((a&(top-1))<<(width*8))+b
                return a,p
            pool=[]
            for i in range(cnt):
                (delta,)=u('I',off+h+4*i,off+start)
                units,p=quantity(off+start+delta)
                length,p=quantity(p) if utf8 else (units*2,p)
                term=1 if utf8 else 2
                if length>8192 or p+length+term>datalimit or any(raw[p+length:p+length+term]):
                    raise Unsupported('invalid string bytes')
                try: pool.append(raw[p:p+length].decode('utf-8' if utf8 else 'utf-16-le'))
                except UnicodeError as e: raise Unsupported('invalid string encoding') from e
        elif typ==0x180:
            if h!=8 or (sz-h)%4 or (sz-h)//4>16384 or ids: raise Unsupported('invalid resource map')
            ids=list(u('I'*((sz-h)//4),off+h,end))
        elif typ in (0x102,0x103):
            if h<16: raise Unsupported('invalid XML node')
            ns,i=u('II',off+h,end); q=(string(ns),string(i))
            if typ==0x103:
                if sz!=h+8 or not stack or stack[-1][0]!=q: raise Unsupported('unbalanced layout')
                stack.pop()
            else:
                nodes+=1
                if not q[1] or nodes>MAX_NODES or len(stack)>=48:raise Unsupported('layout node limit')
                start,stride,count=u('HHH',off+h+8,end)
                p=off+h+start
                if start<20 or stride<20 or count>96 or p+stride*count>end:raise Unsupported('invalid layout attributes')
                attrs=[]; names=set()
                for j in range(count):
                    x=p+stride*j
                    namespace,name,rawidx,size,zero,kind,d=u('IIIHBBI',x,end)
                    key=(string(namespace),string(name))
                    if not key[1] or key in names or size!=8 or zero:raise Unsupported('invalid layout attribute')
                    names.add(key)
                    attrs.append({'namespace':key[0],'name':key[1],'attribute_id':f'0x{ids[name]:08x}' if name<len(ids) else None,
                                  'type':kind,'data':f'0x{d:08x}' if kind!=3 else None,
                                  'value':string(d) if kind==3 else string(rawidx)})
                node={'tag':q[1],'namespace':q[0],'attributes':attrs,'children':[]}
                (stack[-1][1]['children'] if stack else roots).append(node)
                stack.append((q,node))
        elif typ not in (0x100,0x101,0x104):raise Unsupported('unsupported binary XML chunk')
        off=end
    if stack or len(roots)!=1:raise Unsupported('incomplete compiled layout')
    return roots[0]

def inspect_layouts(path):
    with path.open('rb') as f:
        f.seek(0,2)
        if not 0<f.tell()<=SINGLE: raise Unsupported('APK outside diagnostic limit')
        f.seek(0)
        with zipfile.ZipFile(f) as z:
            entries=z.infolist(); names=[i.filename for i in entries]
            if len(entries)>4096 or len(set(names))!=len(names):raise Unsupported('duplicate entries or archive entry limit')
            picked=[i for i in entries if re.fullmatch(r'res/layout(?:-[A-Za-z0-9_+-]+)?/[A-Za-z0-9_]+\.xml',i.filename)]
            if len(picked)>MAX_LAYOUTS or sum(i.file_size for i in picked)>4*1024*1024:raise Unsupported('layout inventory limit')
            return {'resource_table_present':'resources.arsc' in names,
                    'layouts':{i.filename:layout(read_member(z,i)) for i in sorted(picked,key=lambda i:i.filename)},
                    'status':'layout metadata only; no resource resolution, rendering or execution'}
