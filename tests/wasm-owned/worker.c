/* Local proof only: read stored owned APK DEX and execute a tiny integer method.
 * No libc, imports, WASI, filesystem or host functions. No launcher changes. */
typedef unsigned char u8;
typedef unsigned int u32;
static u8 in[262144];
static const u8 *dex;
static u32 size, failed;
static int ok(u32 p,u32 n) { return p<=size && n<=size-p; }
static u32 rd(u32 p,u32 n) {
    if (!ok(p,n)) { failed=1; return 0; }
    u32 r=0; for(u32 i=0;i<n;i++) r|=(u32)dex[p+i]<<(8*i); return r;
}
static u32 uleb(u32 *p) {
    u32 v=0;
    for(u32 s=0;s<32;s+=7) {u32 x=rd((*p)++,1); if (s==28 && x>=16) break;
        v|=(x&127)<<s; if(!(x&128)) return v;}
    failed=1; return 0;
}
static int eq(u32 p,const char *s,u32 n) {
    if(!ok(p,n)) return 0;
    for(u32 i=0;i<n;i++) if(dex[p+i]!=(u8)s[i]) return 0;
    return 1;
}
static int str(u32 i,const char *s,u32 len) {
    u32 count=rd(56,4), tab=rd(60,4);
    if(count>4096 || i>=count || !ok(tab,count*4)) return 0;
    u32 p=rd(tab+4*i,4);
    return uleb(&p)==len && eq(p,s,len) && rd(p+len,1)==0;
}
static int type_is(u32 i,const char *name,u32 n) {
    u32 count=rd(64,4), at=rd(68,4);
    return count<=4096 && i<count && ok(at,count*4) && str(rd(at+i*4,4),name,n);
}
u32 input(void) {return (u32)in;}
static u8 output[128];
u32 text_output(void) { return (u32)output; }
int run(u32 n,int seed,int kind) {
    if(n<30 || n>sizeof(in) || kind<0 || kind>3) return -1;
    const char* names[]={"next","start","title","button"};
    const u32 lengths[]={4,5,5,6};
    dex=in; size=n; failed=0;
    if(rd(0,4)!=0x04034b50 || rd(6,2)!=0 || rd(8,2)!=0 || rd(26,2)!=11 || !eq(30,"classes.dex",11)) return -2;
    u32 off=41+rd(28,2), dlen=rd(18,4);
    if(dlen!=rd(22,4)||!ok(off,dlen) || dlen<112) return -2;
    dex=in+off; size=dlen;
    if(!eq(0,"dex\n035\0",8)||rd(32,4)!=size||rd(36,4)!=112||rd(40,4)!=0x12345678) return -3;
    u32 ct=rd(96,4), co=rd(100,4), mt=rd(88,4), mo=rd(92,4), pt=rd(72,4), po=rd(76,4);
    if(ct>128 || mt>4096 || pt>4096 || !ok(co,32*ct) || !ok(mo,8*mt) || !ok(po,12*pt)) return -3;
    for(u32 k=0;k<ct;k++) {
        u32 class_id=rd(co+32*k,4), p=rd(co+32*k+24,4);
        if(!p) continue;
        u32 stat=uleb(&p), inst=uleb(&p), direct=uleb(&p), virt=uleb(&p);
        if(failed||stat>512||inst>512||direct>512||virt>512) return -3;
        for(u32 j=0;j<stat+inst;j++){uleb(&p);uleb(&p);}
        u32 method=0;
        for(u32 j=0;j<direct;j++) {
            u32 delta=uleb(&p), flags=uleb(&p), code=uleb(&p);
            if(failed||delta>=mt||method>=mt-delta) return -3;
            method+=delta;
            if(!(flags&8) || !str(rd(mo+method*8+4,4),names[kind],lengths[kind])) continue;
            u32 m=mo+method*8, proto=rd(m+2,2);
            if(rd(m,2)!=class_id || proto>=pt) return -3;
            u32 args=rd(po+proto*12+8,4);
            if (kind==0 && (!type_is(rd(po+proto*12+4,4),"I",1) || !args ||
                !ok(args,6) || rd(args,4)!=1 || !type_is(rd(args+4,2),"I",1))) return -3;
            if(kind!=0 && (args || !type_is(rd(po+proto*12+4,4),kind==1?"I":"Ljava/lang/String;",kind==1?1:18))) return -3;
            if(!ok(code,16)||rd(code+6,2)!=0) return -4;
            u32 registers=rd(code,2), parameters=rd(code+2,2), units=rd(code+12,4);
            if(!registers||registers>8||parameters!=(kind==0)||parameters>registers||units>32||!ok(code+16,2*units)) return -4;
            int r[8]={0}; u32 types[8]={0};
            if(kind==0) {r[registers-1]=seed;types[registers-1]=1;}
            for(u32 pc=0;pc<units;) {
                u32 word=rd(code+16+2*pc++,2), op=word&255, top=word>>8;
                u32 dst=op==0x12 ? top&15 : top;
                if(dst>=registers) return -4;
                if(op==0x12) { int x=(int)(top>>4); r[dst]=x<8?x:x-16; types[dst]=1; }
                else if(op==0x13 || op==0x1a || op==0xd8) {
                    if(pc>=units) return -4;
                    u32 extra=rd(code+16+2*pc++,2);
                    if(op==0x13) {r[dst]=(int)extra-(extra>32767?65536:0);types[dst]=1;}
                    else if(op==0x1a) {r[dst]=(int)extra;types[dst]=2;}
                    else {
                        u32 src=extra&255;
                        if(src>=registers||types[src]!=1||r[src]<0||r[src]>10000) return -4;
                        int lit=(int)(extra>>8); if(lit>127) lit-=256;
                        r[dst]=r[src]+lit;types[dst]=1;
                    }
                } else if (op==0x0f && kind<2 && types[dst]==1 && r[dst]>=0 && r[dst]<=10000) return r[dst];
                else if(op==0x11 && kind>=2 && types[dst]==2) {
                    u32 count=rd(56,4), tab=rd(60,4), i=(u32)r[dst];
                    if(count>4096 || i>=count || !ok(tab,count*4)) return -3;
                    u32 at=rd(tab+4*i,4), len=uleb(&at);
                    if(failed||!len||len>=sizeof(output)||!ok(at,len+1)||rd(at+len,1)) return -3;
                    for(u32 j=0;j<len;j++) {
                        u32 ch=rd(at+j,1);
                        if(ch<32||ch>126) return -4;
                        output[j]=(u8)ch;
                    }
                    output[len]=0; return (int)len;
                } else return -4;
            }
            return -4;
        }
    }
    return -4;
}
