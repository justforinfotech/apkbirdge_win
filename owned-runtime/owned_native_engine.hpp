#pragma once
#include "ui_wire.hpp"
#include <map>
#include <string>
#include <stdexcept>
#include <variant>
#include <deque>
namespace engine {
using S=std::string;
struct Method {S cls,name;std::vector<S> params;S ret;};
struct Body {unsigned regs,in,is_static;std::vector<unsigned> words,boundaries;};
struct View {unsigned id;S type,text;};
struct Program {S activity;std::vector<S> strings,types;std::vector<Method> methods;std::vector<std::array<S,3>> fields;std::map<S,S> parents;std::map<unsigned,Body> bodies;std::map<unsigned,S> strings_res;std::map<unsigned,std::vector<View>> layouts;};
struct Ref {unsigned i;};using Value=std::variant<int32_t,Ref,S>;
struct Object {S type,text;std::map<unsigned,Value> fields;std::map<S,int32_t> bundle;unsigned listener=0;};
constexpr auto A="Landroid/app/Activity;", O="Ljava/lang/Object;", B="Landroid/os/Bundle;", V="Landroid/view/View;", T="Landroid/widget/TextView;", W="Landroid/widget/Button;", L="Landroid/view/View$OnClickListener;", J="Ljava/lang/String;";
inline void need(bool v){if(!v)throw std::runtime_error("unsupported engine operation");}
inline int32_t sx(uint32_t n,unsigned m){return static_cast<int32_t>((n^(uint32_t(1)<<(m-1)))-(uint32_t(1)<<(m-1)));}
class VM {
 const Program& p;std::deque<Object> objs;std::map<unsigned,Ref> views;unsigned fuel=0,layout_id=0;Ref activity{0};
 Ref make(const S& s){need(objs.size()<128);objs.push_back(Object{s,{},{},{},0});return {unsigned(objs.size())};}
 Object& get(Ref r){need(r.i>0);return objs.at(r.i-1);}
 bool sub(S c,const S& k){for(int i=0;i<16;++i){if(c==k)return true;auto it=p.parents.find(c);if(it!=p.parents.end())c=it->second;else if(c==W)c=T;else if(c==T)c=V;else if(c==A||c==V||c==B)c=O;else return false;}return false;}
 int lookup(const S& c,const S& n,const std::vector<S>& a,const S& r){for(unsigned i=0;i<p.methods.size();++i){auto& m=p.methods[i];if(m.cls==c&&m.name==n&&m.params==a&&m.ret==r)return int(i);}return -1;}
 Value host(const Method& m,const std::vector<Value>& a){
  auto& obj=get(std::get<Ref>(a.at(0)));auto is=[&](const char* name,std::vector<S> params,const char* ret){return m.name==name&&m.params==params&&m.ret==ret;};
  if((m.cls==A||m.cls==O)&&is("<init>",{},"V"))return 0;
  if(m.cls==A&&(is("onCreate",{B},"V")||is("onSaveInstanceState",{B},"V")))return 0;
  if(sub(m.cls,A)&&is("setContentView",{"I"},"V")){
   auto requested=std::get<int32_t>(a.at(1));const auto& layout=p.layouts.at(requested);layout_id=static_cast<unsigned>(requested);views.clear();for(const auto& v:layout){auto r=make(v.type);get(r).text=v.text;need(views.emplace(v.id,r).second);}return 0;}
  if(sub(m.cls,A)&&is("findViewById",{"I"},V)){auto i=views.find(std::get<int32_t>(a.at(1)));return i==views.end()?Value(0):Value(i->second);}
  if((m.cls==T||m.cls==W)&&is("setText",{"I"},"V")){obj.text=p.strings_res.at(std::get<int32_t>(a.at(1)));return 0;}
  if((m.cls==V||m.cls==W)&&is("setOnClickListener",{L},"V")){obj.listener=std::get<Ref>(a.at(1)).i;return 0;}
  if(m.cls==B&&is("getBoolean",{J},"Z")){auto i=obj.bundle.find(std::get<S>(a.at(1)));return i==obj.bundle.end()?0:i->second;}
  if(m.cls==B&&is("putBoolean",{J,"Z"},"V")){auto val=std::get<int32_t>(a.at(2));need(val==0||val==1);obj.bundle[std::get<S>(a.at(1))]=val;return 0;}
  throw std::runtime_error("unsupported host method");
 }
 Value call(unsigned id,const std::vector<Value>& args,unsigned depth){
  need(depth<18&&id<p.methods.size());const auto& m=p.methods[id];auto it=p.bodies.find(id);
  if(it==p.bodies.end())return host(m,args);
  const auto& b=it->second;need(b.in==args.size()&&b.regs>=b.in&&b.regs<=32&&b.in==m.params.size()+!b.is_static);
  if(!b.is_static)need(sub(get(std::get<Ref>(args.at(0))).type,m.cls));
  std::vector<Value> v(b.regs);std::copy(args.begin(),args.end(),v.begin()+b.regs-b.in);
  const auto& w=b.words;Value result=0;S pending;int pc=0;
  for(;;){need(fuel>0);--fuel;need(pc>=0&&std::binary_search(b.boundaries.begin(),b.boundaries.end(),unsigned(pc)));
   unsigned op=w.at(pc)&255,a=w.at(pc)>>8,l=a&15,h=a>>4;int next=pc+1;auto reg=[&](unsigned n)->Value&{return v.at(n);};
   if(op==10||op==12){need(op==10?pending=="Z":pending.starts_with('L'));reg(a)=result;}pending.clear();
   switch(op){
    case 10:case 12:break;
    case 14:need(m.ret=="V");return 0;
    case 0x12:reg(l)=sx(h,4);break;
    case 0x14:reg(a)=sx(w.at(pc+1)|(w.at(pc+2)<<16),32);next+=2;break;
    case 0x15:reg(a)=sx(w.at(pc+1)<<16,32);++next;break;
    case 0x1a:reg(a)=p.strings.at(w.at(pc+1));++next;break;
    case 0x1f:{auto ref=std::get_if<Ref>(&reg(a));need(ref?sub(get(*ref).type,p.types.at(w.at(pc+1))):std::get<int32_t>(reg(a))==0);++next;break;}
    case 0x22:{auto& t=p.types.at(w.at(pc+1));need(p.parents.contains(t));reg(a)=make(t);++next;break;}
    case 0x28:next=pc+sx(a,8);break;
    case 0x38:{auto q=std::get_if<int32_t>(&reg(a));next=q&&!*q?pc+sx(w.at(pc+1),16):pc+2;break;}
    case 0x54:case 0x55:case 0x5b:case 0x5c:{
     const auto k=w.at(pc+1);const auto& field=p.fields.at(k);auto& obj=get(std::get<Ref>(reg(h)));need(sub(obj.type,field[0])&&p.parents.contains(field[0]));
     const bool flag=op==0x55||op==0x5c;need(flag?field[2]=="Z":field[2].starts_with('L'));
     if(op==0x54||op==0x55){auto f=obj.fields.find(k);reg(l)=f==obj.fields.end()?Value(0):f->second;}
     else{auto ref=std::get_if<Ref>(&reg(l));need(flag?(!ref&&(std::get<int32_t>(reg(l))==0||std::get<int32_t>(reg(l))==1)):(ref?sub(get(*ref).type,field[2]):std::get<int32_t>(reg(l))==0));obj.fields[k]=reg(l);}++next;break;}
    case 0x6e:case 0x6f:case 0x70:case 0x71:{
     unsigned target=w.at(pc+1),rr=w.at(pc+2);auto& tm=p.methods.at(target);bool st=op==0x71;need(h<=5&&h==tm.params.size()+!st);
     std::vector<Value> av;for(unsigned i=0;i<h;++i)av.push_back(reg(i==4?l:((rr>>(4*i))&15)));
     if(!st){auto c=get(std::get<Ref>(av.at(0))).type;need(sub(c,tm.cls));if(op==0x6e){auto cand=lookup(c,tm.name,tm.params,tm.ret);if(cand>=0&&p.bodies.contains(cand))target=unsigned(cand);}}
     const auto f=p.bodies.find(target);need(f==p.bodies.end()?!st:bool(f->second.is_static)==st);
     result=call(target,av,depth+1);pending=p.methods.at(target).ret;next+=2;break;}
    case 0xdf:reg(a)=std::get<int32_t>(reg(w.at(pc+1)&255))^sx(w.at(pc+1)>>8,8);++next;break;
    default:need(false);
   }pc=next;
  }
 }
 void run(const S& c,const S& n,const std::vector<S>& pms,const std::vector<Value>& a){int id=lookup(c,n,pms,"V");need(id>=0&&p.bodies.contains(id));fuel=2048;call(unsigned(id),a,0);}
public:
 explicit VM(const Program& prog):p(prog){}
 void start(){activity=make(p.activity);run(p.activity,"<init>",{},{activity});run(p.activity,"onCreate",{B},{activity,0});}
 unsigned layoutId() const {return layout_id;}
 void click(unsigned id){auto view=views.at(id);auto ref=Ref{get(view).listener};run(get(ref).type,"onClick",{V},{ref,view});}
 wire::Bytes frame(unsigned seq){need(views.size()<=16);wire::Bytes b;wire::u32(b,seq);b.push_back(static_cast<unsigned char>(views.size()));for(auto [id,r]:views){auto& v=get(r);need(v.text.size()<=160);wire::u32(b,id);b.push_back(v.listener!=0);b.push_back(static_cast<unsigned char>(v.text.size()));b.insert(b.end(),v.text.begin(),v.text.end());}need(wire::frame(b,seq));return b;}
};
}
