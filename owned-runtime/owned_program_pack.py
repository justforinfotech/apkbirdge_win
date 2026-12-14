"""Pack a bounded native program from a selected, verified project-owned APK."""
from struct import pack
from owned_engine_lab import Lab, demand

CAP=32768

def pack_owned(admission):
    lab=Lab.from_owned(admission)
    with lab.host.z:
        d,h=lab.vm.d,lab.host
        b=bytearray(b'ABP1')
        def num(x):
            b.extend(pack('<I',x));demand(len(b)<=CAP,'program byte limit')
        def s(x):
            a=x.encode('utf-8');demand(len(a)<=256 and all(c>=32 for c in a),'program string limit')
            num(len(a));b.extend(a);demand(len(b)<=CAP,'program byte limit')
        def seq(items,write,cap=256):
            demand(len(items)<=cap,'program record limit');num(len(items))
            for item in items:write(item)
        def method(m):
            cls,name,args,ret=m;s(cls);s(name);seq(args,s,5);s(ret)
        def code(entry):
            m,(r,i,st,u,ends)=entry
            num(d.methods.index(m));num(r);num(i);num(int(st));seq(u,num,1024);seq(ends,num,1024)
        def pair(row):
            a,c=row;s(a);s(c or '')
        def string_res(rid):num(rid);s(h.resource(rid,'string'))
        def layout_res(rid):
            num(rid);h.inflate(rid)
            def view(item):
                k,v=item;num(k);s(v.cls);s(v.data.get('text',''))
            seq(sorted(h.views.items()),view,16)
        s(lab.activity);seq(d.strings,s);seq(d.types,s);seq(d.methods,method)
        seq(d.fields,lambda row:[s(x) for x in row]);seq(list(d.classes.items()),pair)
        seq(list(d.code.items()),code);seq([rid for rid,r in h.table.items() if r['type']=='string'],string_res)
        seq([rid for rid,r in h.table.items() if r['type']=='layout'],layout_res,32)
        return bytes(b)
