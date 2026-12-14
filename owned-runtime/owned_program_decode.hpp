#pragma once
#include "owned_native_engine.hpp"
namespace engine {
constexpr unsigned PROGRAM_CAP=32768;
class ProgramReader {
 std::span<const unsigned char> b;size_t pos=4;
 unsigned num(){need(b.size()-pos>=4);auto n=wire::get32(b,pos);pos+=4;return n;}
 unsigned cap(unsigned limit){auto n=num();need(n<=limit);return n;}
 S str(){auto n=cap(256);need(n<=b.size()-pos);auto p=b.subspan(pos,n);need(wire::utf8(p));pos+=n;return S(p.begin(),p.end());}
 template<typename Fn> void many(unsigned count,Fn f){for(unsigned n=cap(count);n;--n)f();}
 unsigned width(unsigned op){switch(op){
  case 10:case 12:case 14:case 0x12:case 0x28:return 1;
  case 0x15:case 0x1a:case 0x1f:case 0x22:case 0x38:case 0x54:case 0x55:case 0x5b:case 0x5c:case 0xdf:return 2;
  case 0x14:case 0x6e:case 0x6f:case 0x70:case 0x71:return 3;
  default:need(false);return 0;
 }}
 void verify(const Program& p,const Body& c){
  std::vector<unsigned> starts;const auto& w=c.words;
  for(unsigned i=0;i<w.size();){auto op=w[i]&255;auto sz=width(op);need(sz<=w.size()-i);starts.push_back(i);
   if(op==0x1a)need(w[i+1]<p.strings.size());
   if(op==0x1f||op==0x22)need(w[i+1]<p.types.size());
   if(op==0x54||op==0x55||op==0x5b||op==0x5c)need(w[i+1]<p.fields.size());
   if(op>=0x6e&&op<=0x71)need(w[i+1]<p.methods.size());
   i+=sz;
  }
  need(!starts.empty()&&starts==c.boundaries);
  for(auto i:starts){auto op=w[i]&255;
   if(op==0x28||op==0x38){auto dest=int(i)+(op==0x28?sx(w[i]>>8,8):sx(w[i+1],16));
    need(dest>=0&&std::binary_search(starts.begin(),starts.end(),unsigned(dest)));}
  }
 }
public:
 explicit ProgramReader(std::span<const unsigned char> p):b(p){need(b.size()>=4&&b.size()<=PROGRAM_CAP&&b[0]=='A'&&b[1]=='B'&&b[2]=='P'&&b[3]=='1');}
 Program parse(){
  Program p;
  p.activity=str();many(256,[&]{p.strings.push_back(str());});many(256,[&]{p.types.push_back(str());});
  many(256,[&]{Method m;m.cls=str();m.name=str();many(5,[&]{m.params.push_back(str());});m.ret=str();p.methods.push_back(std::move(m));});
  many(256,[&]{std::array<S,3> row{str(),str(),str()};p.fields.push_back(std::move(row));});
  many(256,[&]{auto k=str(),v=str();need(!k.empty()&&p.parents.emplace(std::move(k),std::move(v)).second);});
  need(p.parents.contains(p.activity));
  many(256,[&]{auto id=num();need(id<p.methods.size());Body f{};f.regs=cap(32);f.in=cap(5);f.is_static=cap(1);
    need(f.regs>=f.in&&f.in==p.methods[id].params.size()+!f.is_static);
    many(1024,[&]{f.words.push_back(cap(65535));});many(1024,[&]{f.boundaries.push_back(cap(1023));});verify(p,f);
    need(p.bodies.emplace(id,std::move(f)).second);
  });
  many(256,[&]{auto id=num();auto value=str();need(id&&p.strings_res.emplace(id,std::move(value)).second);});
  many(32,[&]{auto id=num();std::vector<View> rows;unsigned prior=0;
   many(16,[&]{auto k=num();auto type=str(),text=str();need(k>prior&&text.size()<=160&&(type==T||type==W||type=="Landroid/widget/LinearLayout;"));prior=k;rows.push_back({k,std::move(type),std::move(text)});});
   need(id&&p.layouts.emplace(id,std::move(rows)).second);
  });
  need(pos==b.size()&&!p.layouts.empty());return p;
 }
};
}
