"""In-memory Android API slice for the owned DEX lab. Not the Android framework."""
from io import BytesIO
from zipfile import ZipFile
from pathlib import Path
from hashlib import sha256
from dex_engine import Dex, VM, Obj, Unsupported, demand
from owned_admission import admit, OWNED_FIXTURES
from layouts import ANDROID, layout, read_member
from resources import parse, resolve, CAP

A='Landroid/app/Activity;'; O='Ljava/lang/Object;'; B='Landroid/os/Bundle;'
V='Landroid/view/View;'; T='Landroid/widget/TextView;'; W='Landroid/widget/Button;'
L='Landroid/view/View$OnClickListener;'; S='Ljava/lang/String;'
class Host:
    parents={A:O,B:O,V:O,T:V,W:T,'Landroid/widget/LinearLayout;':V}
    def __init__(self,z):
        self.z=z; self.views={}; self.root=None
        with z.open('resources.arsc') as f:self.table=parse(f.read(CAP+1))
    def resource(self,key,kind):
        demand(key in self.table and self.table[key]['type']==kind,'resource type')
        t,v=resolve(self.table,key);demand(t==3,'resource value');return v
    def inflate(self,rid):
        self.layout_id=rid; name=self.resource(rid,'layout');demand(name.startswith('res/layout/') and name.count('/')==2 and name.endswith('.xml'),'layout path')
        self.views={}
        def node(element):
            tag=element['tag'];demand(tag in ('LinearLayout','TextView','Button') and not element['namespace'],'widget type')
            view=Obj('Landroid/widget/'+tag+';');view.data['children']=[node(e) for e in element['children']]
            for a in element['attributes']:
                if a['namespace']!=ANDROID:continue
                if a['name']=='id':
                    k=int(a['data'],16);demand(a['type']==1 and k not in self.views and k in self.table and self.table[k]['type']=='id','view id');self.views[k]=view
                if a['name']=='text':
                    demand(a['type'] in (1,3),'view text type');view.data['text']=self.resource(int(a['data'],16),'string') if a['type']==1 else a['value']
            return view
        self.root=node(layout(read_member(self.z,self.z.getinfo(name))))
    def invoke(self,m,values):
        c,n,p,r=m; obj,*args=values
        if (c,n,p,r) in ((O,'<init>',(),'V'),(A,'<init>',(),'V'),(A,'onCreate',(B,),'V'),(A,'onSaveInstanceState',(B,),'V')):return None
        if (n,p,r)==('setContentView',('I',),'V') and (c==A or self.vm.subtype(c,A)): self.inflate(args[0]);return None
        if (n,p,r)==('findViewById',('I',),V) and (c==A or self.vm.subtype(c,A)):return self.views.get(args[0],0)
        if (c,n,p,r)==(B,'getBoolean',(S,),'Z'):return obj.data.get(args[0],0)
        if (c,n,p,r)==(B,'putBoolean',(S,'Z'),'V'):obj.data[args[0]]=args[1];return None
        if c in (T,W) and (n,p,r)==('setText',('I',),'V'):obj.data['text']=self.resource(args[0],'string');return None
        if c in (W,V) and (n,p,r)==('setOnClickListener',(L,),'V') and isinstance(args[0],Obj):obj.data['listener']=args[0];return None
        raise Unsupported('host method not in the in-memory API slice: '+str(m))

class Lab:
    @classmethod
    def from_owned(cls, sample):
        # Recheck the exact bytes and launcher at the only lab entry point.
        digest=sha256(sample.apk_bytes).hexdigest()
        if digest not in OWNED_FIXTURES or (sample.signer,sample.package,sample.activity)!=OWNED_FIXTURES[digest]:
            raise Unsupported('not a pinned owned test fixture')
        z=ZipFile(BytesIO(sample.apk_bytes))
        try: return cls(z,sample.activity)
        except BaseException: z.close(); raise
    def __init__(self,z,launcher):
        with z.open('classes.dex') as f:data=f.read(65537)
        self.host=Host(z);self.vm=self.host.vm=VM(Dex(data),self.host)
        self.activity='L'+launcher.replace('.','/')+';'
        demand(self.vm.subtype(self.activity,A),'launcher is not a supported Activity')
    def start(self,bundle=0):
        self.app=Obj(self.activity)
        self.vm.run((self.activity,'<init>',(),'V'),[self.app]);self.vm.run((self.activity,'onCreate',(B,),'V'),[self.app,bundle])
    def click(self,rid):
        view=self.host.views[rid];listener=view.data['listener'];self.vm.run((listener.cls,'onClick',(V,),'V'),[listener,view])
    def save(self):
        bundle=Obj(B);self.vm.run((self.activity,'onSaveInstanceState',(B,),'V'),[self.app,bundle]);return bundle
