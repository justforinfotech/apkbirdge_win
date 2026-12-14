"""Owned-only DEX 035 lab interpreter. No guest OS, native calls, or guest I/O."""
from dataclasses import dataclass, field
import struct, hashlib, zlib

class Unsupported(ValueError): pass

def demand(ok, message):
    if not ok: raise Unsupported(message)

class Dex:
    def __init__(self, b):
        self.b=b
        demand(112<=len(b)<=65536 and b[:8]==b'dex\n035\x00','DEX version/size')
        demand(self.at('III',32)==(len(b),112,0x12345678),'DEX header')
        demand(b[12:32]==hashlib.sha1(b[32:]).digest() and self.at('I',8)[0]==zlib.adler32(b[12:]),'DEX integrity')
        self.strings=[self.string(p) for p, in self.table(56,'I')]
        self.types=[self.pick(self.strings,i) for i, in self.table(64,'I')]
        self.protos=[]
        for _,r,p in self.table(72,'III'):
            n=self.at('I',p)[0] if p else 0
            demand(n<=16,'parameter count')
            self.protos.append((tuple(self.pick(self.types,i) for i in self.at('H'*n,p+4)) if n else (),self.pick(self.types,r)))
        self.fields=[(self.pick(self.types,c),self.pick(self.strings,s),self.pick(self.types,t)) for c,t,s in self.table(80,'HHI')]
        self.methods=[(self.pick(self.types,c),self.pick(self.strings,s),*self.pick(self.protos,p)) for c,p,s in self.table(88,'HHI')]
        self.classes={}; self.code={}
        for c,flags,parent,_,_,ann,p,static in self.table(96,'IIIIIIII'):
            name=self.pick(self.types,c)
            demand(name not in self.classes,'duplicate class')
            self.classes[name]=None if parent==0xffffffff else self.pick(self.types,parent)
            if not p: continue
            sizes=[]
            for _ in range(4): n,p=self.leb(p);sizes.append(n)
            demand(sum(sizes)<=256,'member count')
            for _ in range(sizes[0]+sizes[1]): _,p=self.leb(p);_,p=self.leb(p)
            for count in sizes[2:]:
                idx=0
                for _ in range(count):
                    delta,p=self.leb(p);idx+=delta;flags,p=self.leb(p);body,p=self.leb(p)
                    m=self.pick(self.methods,idx)
                    demand(m[0]==name and m[1]!='<clinit>' and m not in self.code and not flags & 0x100,'method owner/flags')
                    if body:self.code[m]=self.body(body,bool(flags&8))
    def at(self,fmt,p):
        demand(0<=p<=len(self.b)-struct.calcsize('<'+fmt),'DEX bounds')
        return struct.unpack_from('<'+fmt,self.b,p)
    @staticmethod
    def pick(items,i):
        demand(0<=i<len(items),'DEX index');return items[i]
    def table(self,p,fmt):
        n,o=self.at('II',p);size=struct.calcsize('<'+fmt)
        demand(n<=2048 and (not n or o>=112),'DEX table limit')
        return [self.at(fmt,o+i*size) for i in range(n)]
    def leb(self,p):
        v=0
        for i in range(5):
            x,=self.at('B',p+i);v|=(x&127)<<(7*i)
            if x<128 and v<=0xffffffff:return v,p+i+1
        raise Unsupported('ULEB128')
    def string(self,p):
        n,p=self.leb(p);end=self.b.find(b'\0',p,p+1025)
        demand(n<=1024 and end>=p and self.b[p:end].isascii() and end-p==n,'DEX string outside ASCII subset')
        return self.b[p:end].decode('ascii')
    def body(self,p,static):
        r,i,o,t,_,n=self.at('HHHHII',p)
        demand(p%4==0 and i<=r<=32 and o<=5 and not t and 0<n<=512,'DEX method shape')
        u=self.at('H'*n,p+16); ends={};branches=[];k=0
        widths={0x0a:1,0x0c:1,0x0e:1,0x12:1,0x14:3,0x15:2,0x1a:2,0x1f:2,0x22:2,0x28:1,0x38:2,0x54:2,0x55:2,0x5b:2,0x5c:2,0x6e:3,0x6f:3,0x70:3,0x71:3,0xdf:2}
        while k<n:
            op=u[k]&255;w=widths.get(op,0)
            demand(w and k+w<=n,f'unsupported instruction {op:02x}')
            ends[k]=k+w
            if op in (0x28,0x38):branches.append(k+(signed(u[k]>>8,8) if op==0x28 else signed(u[k+1],16)))
            k+=w
        demand(all(x in ends for x in branches),'invalid branch target')
        return r,i,static,u,ends

def signed(x,bits):return (x^(1<<(bits-1)))-(1<<(bits-1))
@dataclass(eq=False)
class Obj:
    cls:str
    fields:dict=field(default_factory=dict)
    data:dict=field(default_factory=dict)

class VM:
    def __init__(self,dex,host):self.d=dex;self.h=host
    def subtype(self,cls,want):
        for _ in range(16):
            if cls==want:return True
            cls=self.d.classes.get(cls,self.h.parents.get(cls))
            if cls is None:return False
        return False
    def run(self,method,args):
        self.fuel=2048;self.allocations=0
        return self.call(method,args,0)
    def call(self,m,args,depth):
        demand(depth<18,'call stack limit'); code=self.d.code.get(m)
        if code is None:return self.h.invoke(m,args)
        r,i,static,u,ends=code;demand(i==len(args)==len(m[2])+(not static),'argument count')
        if not static:demand(isinstance(args[0],Obj) and self.subtype(args[0].cls,m[0]),'invalid target')
        v=[0]*r
        if i:v[-i:]=args
        def get(i):return self.d.pick(v,i)
        def put(i,x):self.d.pick(v,i);v[i]=x
        pc=0; result=None; pending=None
        while True:
            self.fuel-=1;demand(self.fuel>=0 and pc in ends,'instruction budget or PC')
            nxt=ends[pc];unit=u[pc];op=unit&255;a=unit>>8;lo=a&15;hi=a>>4
            if op in (0x0a,0x0c):
                demand(pending is not None and (pending=='Z' and op==0x0a or pending.startswith('L') and op==0x0c),'move-result type/position');put(a,result)
            pending=None
            if op in (0x0a,0x0c):pass
            elif op==0x0e:demand(m[3]=='V','return type');return None
            elif op==0x12:put(lo,signed(hi,4))
            elif op==0x14:put(a,signed(u[pc+1]|u[pc+2]<<16,32))
            elif op==0x15:put(a,signed(u[pc+1]<<16,32))
            elif op==0x1a:put(a,self.d.pick(self.d.strings,u[pc+1]))
            elif op==0x1f:
                obj=get(a);target=self.d.pick(self.d.types,u[pc+1]);demand(obj==0 or isinstance(obj,Obj) and self.subtype(obj.cls,target),'cast failed')
            elif op==0x22:
                cls=self.d.pick(self.d.types,u[pc+1]);self.allocations+=1;demand(cls in self.d.classes and self.allocations<=32,'allocation limit or class');put(a,Obj(cls))
            elif op==0x28:nxt=pc+signed(a,8)
            elif op==0x38:
                if get(a)==0:nxt=pc+signed(u[pc+1],16)
            elif op in (0x54,0x55,0x5b,0x5c):
                key=self.d.pick(self.d.fields,u[pc+1]); obj=get(hi)
                demand(isinstance(obj,Obj) and self.subtype(obj.cls,key[0]) and key[0] in self.d.classes,'field target')
                boolean=op in (0x55,0x5c);demand(key[2]=='Z' if boolean else key[2].startswith('L'),'field kind')
                if op in (0x54,0x55):put(lo,obj.fields.get(key,0))
                else:
                    value=get(lo);demand(value in (0,1) if boolean else value==0 or isinstance(value,Obj) and self.subtype(value.cls,key[2]),'field value');obj.fields[key]=value
            elif op in (0x6e,0x6f,0x70,0x71):
                target=self.d.pick(self.d.methods,u[pc+1]); rr=u[pc+2]; regs=[(rr>>(4*k))&15 for k in range(4)]+[lo]
                static_call=op==0x71
                demand(hi<=5 and hi==len(target[2])+int(not static_call),'invoke arguments')
                values=[get(j) for j in regs[:hi]]
                if static_call:
                    body=self.d.code.get(target);demand(body and body[2],'static host calls unsupported')
                else:
                    demand(isinstance(values[0],Obj) and self.subtype(values[0].cls,target[0]),'bad receiver')
                    if op==0x6e:
                        candidate=(values[0].cls,*target[1:]);target=candidate if candidate in self.d.code else target
                    body=self.d.code.get(target);demand(not body or not body[2],'wrong invoke kind')
                result=self.call(target,values,depth+1);pending=target[3]
            elif op==0xdf:
                val=get(u[pc+1]&255);demand(type(val) is int,'xor type');put(a,val^signed(u[pc+1]>>8,8))
            pc=nxt
