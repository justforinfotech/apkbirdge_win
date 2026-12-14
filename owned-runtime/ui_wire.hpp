#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>
#include <algorithm>
namespace wire {
constexpr unsigned START=1,CLICK=2,FRAME=3,CAP=2048;
using Bytes=std::vector<unsigned char>;
inline void u32(Bytes& b,uint32_t n){for(int i=0;i<4;++i)b.push_back(static_cast<unsigned char>(n>>(8*i)));}
inline uint32_t get32(std::span<const unsigned char> p,size_t a){uint32_t n=0;for(int i=0;i<4;++i)n|=uint32_t(p[a+i])<<(i*8);return n;}
inline Bytes packet(unsigned kind,const Bytes& p){
 if(kind<1||kind>3||p.size()>CAP)return {};
 Bytes b={'A','B','U','I',static_cast<unsigned char>(kind),static_cast<unsigned char>(p.size()),static_cast<unsigned char>(p.size()>>8)};
 b.insert(b.end(),p.begin(),p.end());return b;
}
inline bool header(std::span<const unsigned char> b,unsigned kind,unsigned& n){
 if(b.size()!=7||kind<1||kind>3||b[0]!='A'||b[1]!='B'||b[2]!='U'||b[3]!='I'||b[4]!=kind)return false;
 n=unsigned(b[5])|(unsigned(b[6])<<8);return n<=CAP;
}
inline bool utf8(std::span<const unsigned char> b){
 for(size_t i=0;i<b.size();){unsigned c=b[i++];if(c<32)return false;if(c<128)continue;
 unsigned n=c>=0xf0&&c<=0xf4?3:c>=0xe0&&c<=0xef?2:c>=0xc2&&c<=0xdf?1:0;
 if(!n||n>b.size()-i)return false; unsigned first=b[i];
 if((c==0xe0&&first<0xa0)||(c==0xed&&first>=0xa0)||(c==0xf0&&first<0x90)||(c==0xf4&&first>=0x90))return false;
 while(n--)if((b[i++]&0xc0)!=0x80)return false;
 }return true;
}
inline bool frame(std::span<const unsigned char> p,unsigned sequence,uint32_t* focused=nullptr){
 if(p.size()<5||p.size()>CAP||!sequence||sequence>16||get32(p,0)!=sequence||p[4]>16)return false;
 uint32_t prior=0;size_t a=5;if(focused)*focused=0;
 for(unsigned i=0;i<p[4];++i){
  if(p.size()-a<6)return false;auto id=get32(p,a);auto click=p[a+4];auto n=p[a+5];a+=6;
  if(!id||id<=prior||click>1||n>160||n>p.size()-a||!utf8(p.subspan(a,n)))return false;
  if(click&&focused&&!*focused)*focused=id;prior=id;a+=n;
 }return a==p.size();
}
}
