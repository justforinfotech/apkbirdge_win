#pragma once
#include <bcrypt.h>
#include "owned_program_decode.hpp"
// Private execution gate for normalized records. Generic format checking is in
// ProgramReader. These are reproducible pack outputs from signed owned APKs.
inline bool pinnedProgram(const wire::Bytes& b){
 if(b.empty()||b.size()>engine::PROGRAM_CAP)return false;
 BCRYPT_ALG_HANDLE alg=nullptr;
 if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
 std::array<unsigned char,32> digest{};
 auto status=BCryptHash(alg,nullptr,0,const_cast<unsigned char*>(b.data()),static_cast<ULONG>(b.size()),digest.data(),static_cast<ULONG>(digest.size()));
 BCryptCloseAlgorithmProvider(alg,0);
 if(status<0)return false;
 constexpr char hex[]="0123456789abcdef";std::string hash;
 for(auto x:digest){hash+=hex[x>>4];hash+=hex[x&15];}
 return hash=="ced72e156dee7ae2b8e2e7bd79163965d0468248c3bd72b82ccfc732708827a6"||
        hash=="a6db3b2d4b23104488c9349d6b4e904a03dc6e0cf1e8c788d756fc5edef7f7db";
}
