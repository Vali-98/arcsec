#include "file_drop_receiver.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include <cstdio>

namespace {
class ProbeData final:public IDataObject {
    LONG references=1;
    bool arcsecOrigin;
public:
    explicit ProbeData(bool origin=false):arcsecOrigin(origin){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** result)override{if(!result)return E_POINTER;*result=nullptr;if(id!=IID_IUnknown && id!=IID_IDataObject)return E_NOINTERFACE;*result=static_cast<IDataObject*>(this);AddRef();return S_OK;}
    ULONG STDMETHODCALLTYPE AddRef()override{return InterlockedIncrement(&references);}
    ULONG STDMETHODCALLTYPE Release()override{auto count=InterlockedDecrement(&references);if(!count)delete this;return count;}
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* format)override{return format && (format->cfFormat==CF_HDROP || (arcsecOrigin && format->cfFormat==RegisterClipboardFormatW(L"ArcsecDragOrigin"))) && (format->tymed&TYMED_HGLOBAL)?S_OK:DV_E_FORMATETC;}
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* format,STGMEDIUM* result)override{
        if(FAILED(QueryGetData(format)))return DV_E_FORMATETC;
        const wchar_t path[]=L"C:\\Arcsec-drop-probe\\\u6587\u66f8.txt\0";
        auto memory=GlobalAlloc(GHND,sizeof(DROPFILES)+sizeof(path));if(!memory)return E_OUTOFMEMORY;
        auto bytes=static_cast<unsigned char*>(GlobalLock(memory));if(!bytes){GlobalFree(memory);return E_OUTOFMEMORY;}
        auto header=reinterpret_cast<DROPFILES*>(bytes);header->pFiles=sizeof(DROPFILES);header->fWide=TRUE;
        std::memcpy(bytes+sizeof(DROPFILES),path,sizeof(path));GlobalUnlock(memory);*result={};result->tymed=TYMED_HGLOBAL;result->hGlobal=memory;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*,STGMEDIUM*)override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*,FORMATETC* result)override{if(result)result->ptd=nullptr;return DATA_S_SAMEFORMATETC;}
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*,STGMEDIUM*,BOOL)override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD,IEnumFORMATETC**)override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*,DWORD,IAdviseSink*,DWORD*)override{return OLE_E_ADVISENOTSUPPORTED;}
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD)override{return OLE_E_ADVISENOTSUPPORTED;}
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**)override{return OLE_E_ADVISENOTSUPPORTED;}
};
class Target final:public IDropTarget {
    LONG references=1;
    HWND window;
    bool supported=false;
    DWORD forward(uint32_t phase,POINTL point,const std::vector<std::wstring>& paths={}) {
        std::vector<unsigned char> bytes(16);
        const uint32_t header[]={phase,static_cast<uint32_t>(point.x),static_cast<uint32_t>(point.y),static_cast<uint32_t>(paths.size())};
        std::memcpy(bytes.data(),header,sizeof(header));
        for(const auto& path:paths){
            auto size=(path.size()+1)*sizeof(wchar_t);
            if(bytes.size()+size>1024*1024)return DROPEFFECT_NONE;
            auto offset=bytes.size();bytes.resize(offset+size);std::memcpy(bytes.data()+offset,path.c_str(),size);
        }
        COPYDATASTRUCT packet{0x41524450,static_cast<DWORD>(bytes.size()),bytes.data()};
        DWORD_PTR effect=0;auto parent=GetParent(window);
        if(!parent || !SendMessageTimeoutW(parent,WM_COPYDATA,reinterpret_cast<WPARAM>(window),reinterpret_cast<LPARAM>(&packet),SMTO_ABORTIFHUNG,250,&effect)){if(phase==0 || phase==3){std::printf("File drag: launcher handoff failed (%lu)\n",GetLastError());std::fflush(stdout);}return DROPEFFECT_NONE;}
        return static_cast<DWORD>(effect)&DROPEFFECT_COPY;
    }
public:
    explicit Target(HWND value):window(value){}
    bool probe(){auto data=new ProbeData(GetPropW(GetParent(window),L"ArcsecDirectDrops")!=nullptr);DWORD effect=DROPEFFECT_COPY;DragEnter(data,0,{4,6},&effect);bool success=effect==DROPEFFECT_COPY;if(success){Drop(data,0,{4,6},&effect);success=effect==DROPEFFECT_COPY;}data->Release();return success;}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** result)override{
        if(!result)return E_POINTER;*result=nullptr;
        if(iid==IID_IUnknown || iid==IID_IDropTarget){*result=static_cast<IDropTarget*>(this);AddRef();return S_OK;}return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef()override{return InterlockedIncrement(&references);}
    ULONG STDMETHODCALLTYPE Release()override{auto value=InterlockedDecrement(&references);if(!value)delete this;return value;}
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data,DWORD,POINTL point,DWORD* effect)override{
        std::printf("File drag: entered native video receiver\n");std::fflush(stdout);
        *effect=DROPEFFECT_NONE;supported=false;
        FORMATETC origin{static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"ArcsecDragOrigin")),nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
        if(!GetPropW(GetParent(window),L"ArcsecDirectDrops") && SUCCEEDED(data->QueryGetData(&origin))){std::printf("File drag: Arcsec source requires direct drops\n");std::fflush(stdout);return S_OK;}
        FORMATETC format{CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};STGMEDIUM medium{};
        if(FAILED(data->GetData(&format,&medium))){std::printf("File drag: source has no filesystem paths\n");std::fflush(stdout);return S_OK;}
        try{
            auto drop=static_cast<HDROP>(medium.hGlobal);auto count=DragQueryFileW(drop,0xffffffff,nullptr,0);
            if(count>0 && count<=256){
                std::vector<std::wstring> paths;
                for(UINT i=0;i<count;++i){auto size=DragQueryFileW(drop,i,nullptr,0);if(!size || size>32767)break;std::wstring path(size+1,L'\0');DragQueryFileW(drop,i,path.data(),size+1);path.resize(size);paths.push_back(std::move(path));}
                if(paths.size()==count){*effect=forward(0,point,paths);supported=*effect!=DROPEFFECT_NONE;}
            }
        }catch(...){*effect=DROPEFFECT_NONE;}
        ReleaseStgMedium(&medium);std::printf("File drag: launcher %s\n",supported?"accepted":"rejected");std::fflush(stdout);return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD,POINTL point,DWORD* effect)override{*effect=supported?forward(1,point):DROPEFFECT_NONE;return S_OK;}
    HRESULT STDMETHODCALLTYPE DragLeave()override{if(supported)forward(2,{});supported=false;return S_OK;}
    HRESULT STDMETHODCALLTYPE Drop(IDataObject*,DWORD,POINTL point,DWORD* effect)override{*effect=supported?forward(3,point):DROPEFFECT_NONE;supported=false;return S_OK;}
};
}
FileDropReceiver::FileDropReceiver(HWND value):window(value){
    if(!GetParent(window))return;
    if(FAILED(OleInitialize(nullptr)))throw std::runtime_error("Cannot initialize stream file drops");initialized=true;
    auto target=new Target(window);auto result=RegisterDragDrop(window,target);target->Release();
    if(FAILED(result)){OleUninitialize();initialized=false;throw std::runtime_error("Cannot register stream file drops");}
    registered=true;SetPropW(window,L"ArcsecDropReceiverReady",reinterpret_cast<HANDLE>(1));
}
void FileDropReceiver::revoke(HWND window){if(GetPropW(window,L"ArcsecDropReceiverReady")){RemovePropW(window,L"ArcsecDropReceiverReady");RevokeDragDrop(window);}}
FileDropReceiver::~FileDropReceiver(){if(registered)revoke(window);if(initialized)OleUninitialize();}
int FileDropReceiver::runProbe(HWND parent){
    if(!IsWindow(parent))throw std::runtime_error("Invalid hidden drop-test parent");
    WNDCLASSW type{};type.hInstance=GetModuleHandleW(nullptr);type.lpszClassName=L"ArcsecDropProbe";
    type.lpfnWndProc=[](HWND window,UINT message,WPARAM w,LPARAM l)->LRESULT{
        if(message==WM_APP+22){auto target=new Target(window);bool success=target->probe();target->Release();PostQuitMessage(success?0:1);return 0;}
        return DefWindowProcW(window,message,w,l);
    };
    if(!RegisterClassW(&type))throw std::runtime_error("Cannot register hidden drop-test window");
    auto window=CreateWindowW(type.lpszClassName,L"",WS_CHILD|WS_VISIBLE,0,0,16,16,parent,nullptr,type.hInstance,nullptr);
    if(!window)throw std::runtime_error("Cannot create hidden drop-test window");
    int result=1;
    {FileDropReceiver receiver(window);std::printf("WINDOW_HANDLE=%llu\n",static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(window)));std::fflush(stdout);
        MSG message{};while(GetMessageW(&message,nullptr,0,0)>0){TranslateMessage(&message);DispatchMessageW(&message);}result=static_cast<int>(message.wParam);}
    DestroyWindow(window);return result;
}
