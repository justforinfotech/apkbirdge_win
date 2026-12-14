"""Bounded read-only AAPT2 resource-table subset: default and landscape plain values."""
import struct, zipfile
from preflight import Unsupported, SINGLE
CAP=2*1024*1024

def parse(raw):
    def read(fmt,p,end):
        if p<0 or p+struct.calcsize('<'+fmt)>end: raise Unsupported('out-of-bounds table field')
        return struct.unpack_from('<'+fmt,raw,p)
    def chunks(p,end):
        while p<end:
            kind,head,size=read('HHI',p,end)
            if head<8 or size<head or size%4 or p+size>end: raise Unsupported('invalid chunk length')
            yield kind,p,head,p+size
            p+=size
    def pool(p,h,e):
        if h<28: raise Unsupported('short string pool')
        count,styled,flags,start,styles=read('IIIII',p+8,p+h)
        if styled or styles: raise Unsupported('styled strings outside subset')
        if count>8192 or h+4*count>start or p+start>e: raise Unsupported('invalid string table')
        utf8=bool(flags&256); fmt,w,msb=('B',1,128) if utf8 else ('H',2,32768)
        def length(q):
            (a,)=read(fmt,q,e);q+=w
            if a&msb:
                (b,)=read(fmt,q,e);q+=w;a=((a&(msb-1))<<(8*w))+b
            return a,q
        out=[];decoded=0
        for i in range(count):
            (idx,)=read('I',p+h+4*i,p+start); n,q=length(p+start+idx)
            n,q=length(q) if utf8 else (2*n,q)
            decoded+=n
            if n>8192 or decoded>CAP or q+n+w>e or any(raw[q+n:q+n+w]):raise Unsupported('invalid string span')
            try: out.append(raw[q:q+n].decode('utf-8' if utf8 else 'utf-16-le'))
            except UnicodeError as ex:raise Unsupported('invalid string encoding') from ex
        return out
    def at(seq,i):
        if i>=len(seq):raise Unsupported('invalid string reference')
        return seq[i]
    if not 12<=len(raw)<=CAP or read('HHII',0,len(raw))!=(2,12,len(raw),1):raise Unsupported('expected one package')
    outer=list(chunks(12,len(raw)))
    if len(outer)!=2 or [x[0] for x in outer]!=[1,0x200]:raise Unsupported('unexpected top-level table')
    strings=pool(*outer[0][1:]); _,base,h,end=outer[1]
    if h not in (284,288):raise Unsupported('unsupported package header')
    (pkg,)=read('I',base+8,base+h)
    t,_,k,_=read('IIII',base+268,base+h)
    if not 1<=pkg<=255 or (h==288 and read('I',base+284,base+h)!=(0,)):raise Unsupported('unsupported package identity')
    entries=list(chunks(base+h,end)); tables={p:pool(p,ch,e) for tag,p,ch,e in entries if tag==1}
    if len(tables)!=2 or t==k or base+t not in tables or base+k not in tables:raise Unsupported('missing package pools')
    types,keys=tables[base+t],tables[base+k]; result={}; observed=set(); count=0
    for tag,p,ch,e in entries:
        if tag==1:continue
        if tag==0x202:
            if ch!=16:raise Unsupported('invalid type spec')
            (values,)=read('I',p+12,p+ch)
            if values>4096 or p+ch+4*values!=e:raise Unsupported('invalid type spec table')
            continue
        if tag!=0x201 or ch<48:raise Unsupported('unsupported resource chunk')
        tid,flags,reserved,n,start=read('BBHII',p+8,p+ch)
        if not tid or flags or reserved or n>4096 or ch+4*n>start or p+start>e:raise Unsupported('unsupported index table')
        c=p+20; (size,)=read('I',c,p+ch)
        if not 28<=size<=64 or c+size!=p+ch:raise Unsupported('unsupported configuration format')
        conf=bytearray(raw[c+4:c+size]); orientation=conf[8]; conf[8]=0
        # No locale/density/screen size/SDK or other configuration sorting yet.
        if orientation not in (0,2) or any(conf):raise Unsupported('configuration outside default/landscape subset')
        profile='land' if orientation==2 else 'default'; type_name=at(types,tid-1)
        if (tid,profile) in observed:raise Unsupported('ambiguous configuration')
        observed.add((tid,profile)); offsets=set()
        for idx in range(n):
            (delta,)=read('I',p+ch+4*idx,p+start)
            if delta==0xffffffff:continue
            count+=1
            if delta%4 or delta in offsets or count>8192:raise Unsupported('resource index limit or duplicate')
            offsets.add(delta); q=p+start+delta
            head,fl,key=read('HHI',q,e)
            if head!=8 or fl&~6:raise Unsupported('complex/compact resource outside subset')
            sz,zero,kind,data=read('HBBI',q+8,e)
            if sz!=8 or zero or kind not in (1,3,0x10,0x11,0x12):raise Unsupported('unsupported resource value')
            key_name=at(keys,key); rid=(pkg<<24)|(tid<<16)|idx
            row=result.setdefault(rid,{'type':type_name,'name':key_name,'profiles':{}})
            if (type_name,key_name)!=(row['type'],row['name']):raise Unsupported('resource name changes across profiles')
            row['profiles'][profile]=(kind,at(strings,data) if kind==3 else data)
        if len(offsets)>1 and any(b-a<16 for a,b in zip(sorted(offsets),sorted(offsets)[1:])):raise Unsupported('overlapping entries')
    return result

def from_apk(path):
    with path.open('rb') as f:
        f.seek(0,2)
        if not 0<f.tell()<=SINGLE: raise Unsupported('archive size limit')
        f.seek(0)
        with zipfile.ZipFile(f) as z:
            entries=z.infolist();names=[i.filename for i in entries]
            if len(entries)>4096 or len(names)!=len(set(names)):raise Unsupported('invalid archive directory')
            info=z.getinfo('resources.arsc')
            if not 0<info.file_size<=CAP or info.compress_type not in (zipfile.ZIP_STORED,zipfile.ZIP_DEFLATED):raise Unsupported('resource table read limit')
            with z.open(info) as member: raw=member.read(CAP+1)
            if len(raw)!=info.file_size:raise Unsupported('unexpected table length')
            return parse(raw)

def resolve(table,rid,profile='default'):
    if profile not in ('default','land'):raise Unsupported('unsupported profile')
    seen=set()
    for _ in range(12):
        if rid in seen or rid not in table:raise Unsupported('cycle or missing/local-only resource reference')
        seen.add(rid); row=table[rid]; value=row['profiles'].get(profile,row['profiles'].get('default'))
        if value is None:raise Unsupported('no matching configuration')
        kind,data=value
        if kind!=1:return kind,data
        rid=data
    raise Unsupported('resource reference depth')
