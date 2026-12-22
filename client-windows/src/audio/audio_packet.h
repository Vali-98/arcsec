#pragma once
#include <vector>
#include <cstdint>
#include <stdexcept>
inline bool audioPacket(const std::vector<unsigned char>& bytes,unsigned& rate,unsigned& frames) {
    if(bytes.size()<4 || bytes[0]!='A'||bytes[1]!='R'||bytes[2]!='C'||bytes[3]!='A')return false;
    if(bytes.size()<16)throw std::runtime_error("Truncated audio packet");
    auto word=[&](unsigned offset){uint32_t value=0;for(unsigned i=0;i<4;++i)value=(value<<8)|bytes[offset+i];return value;};
    rate=word(4);frames=word(12);
    if(rate<8000 || rate>192000 || word(8)!=2 || frames==0 || frames>16384 || bytes.size()!=16+size_t(frames)*8)throw std::runtime_error("Invalid audio packet");
    return true;
}
