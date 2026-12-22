#pragma once
#include <windows.h>
#include <vector>
#include <stdexcept>
#include <cstring>
inline bool cursorPacket(const std::vector<unsigned char>& data,unsigned& width,unsigned& height,unsigned& x,unsigned& y){
    if(data.size()<4||std::memcmp(data.data(),"ARCC",4)!=0)return false;
    if(data.size()<20)throw std::runtime_error("Truncated Mac cursor packet");
    auto word=[&](unsigned at){unsigned value=0;for(unsigned i=0;i<4;++i)value=(value<<8)|data[at+i];return value;};
    width=word(4);height=word(8);x=word(12);y=word(16);
    if(!width||!height||width>256||height>256||x>=width||y>=height||data.size()!=20+size_t(width)*height*4)throw std::runtime_error("Invalid Mac cursor packet");
    return true;
}
inline HCURSOR createMacCursor(const std::vector<unsigned char>& data,unsigned width,unsigned height,unsigned x,unsigned y){
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=static_cast<LONG>(width);info.bmiHeader.biHeight=-static_cast<LONG>(height);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* pixels=nullptr;auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);if(!bitmap)throw std::runtime_error("Cannot create Mac cursor bitmap");
    std::memcpy(pixels,data.data()+20,size_t(width)*height*4);
    std::vector<unsigned char> mask(((width+15)/16)*2*height,0);auto mono=CreateBitmap(static_cast<int>(width),static_cast<int>(height),1,1,mask.data());
    ICONINFO icon{};icon.fIcon=FALSE;icon.xHotspot=x;icon.yHotspot=y;icon.hbmColor=bitmap;icon.hbmMask=mono;
    auto cursor=static_cast<HCURSOR>(CreateIconIndirect(&icon));DeleteObject(bitmap);DeleteObject(mono);
    if(!cursor)throw std::runtime_error("Cannot create Mac cursor");return cursor;
}
