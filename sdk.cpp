// Static read-only 7-Zip adapter. No loader, external codecs or update API.
#include "Common/MyInitGuid.h"
#include "7zip/Common/RegisterArc.h"
#include "7zip/Common/FileStreams.h"
#include "Windows/PropVariant.h"
#include "7zip/ICoder.h"
#include "7zip/IPassword.h"
#include "debug.h"

static const CArcInfo *formats[48];
static unsigned numFormats;
void RegisterArc(const CArcInfo *info) throw() {
    if (numFormats<48) formats[numFormats++]=info;
}
typedef int (*Sink)(void *,const wchar_t *,unsigned,unsigned long long,int);
typedef int (*Writer)(void *,const void *,unsigned);
class Output final: public ISequentialOutStream, public CMyUnknownImp {
    Z7_COM_UNKNOWN_IMP_1(ISequentialOutStream)
public:
    Writer writer;
    void *state;
    STDMETHOD(Write)(const void *data,UInt32 n,UInt32 *used) noexcept override {
        if (used) *used=0;
        if (!writer(state,data,n)) return E_ABORT;
        if (used) *used=n;
        return S_OK;
    }
};
class Extract final: public IArchiveExtractCallback,public CMyUnknownImp {
    Z7_COM_UNKNOWN_IMP_1(IArchiveExtractCallback)
public:
    CMyComPtr<ISequentialOutStream> target;
    unsigned index;
    int result=-1;
    bool active=false;
    STDMETHOD(SetTotal)(UInt64) noexcept override {return S_OK;}
    STDMETHOD(SetCompleted)(const UInt64 *) noexcept override {return S_OK;}
    STDMETHOD(GetStream)(UInt32 i,ISequentialOutStream **stream,Int32 mode) noexcept override {
        *stream=nullptr;
        active=i==index && mode==0;
        if (active) { *stream=target; (*stream)->AddRef(); }
        return S_OK;
    }
    STDMETHOD(PrepareOperation)(Int32) noexcept override {return S_OK;}
    STDMETHOD(SetOperationResult)(Int32 code) noexcept override {if (active) result=code; return S_OK;}
};
extern "C" void sdk_close(void *p) {
    if (p) { auto arc=(IInArchive*)p; arc->Close(); arc->Release(); }
}
extern "C" void *sdk_open(const wchar_t *path,const char *type,void *state,Sink add,int probe) try {
    wcx_debugf(L"sdk_open type=%S probe=%d",type,probe);
    CMyComPtr<IInArchive> arc;
    for (unsigned i=0;i<numFormats;i++)
        if (!_stricmp(type,formats[i]->Name)) { arc=formats[i]->CreateInArchive(); break; }
    if (!arc) { wcx_debugf(L"sdk_open no handler type=%S",type); return nullptr; }
    auto input=new CInFileStream;
    CMyComPtr<IInStream> stream=input;
    // Extension based handlers are also reached while Total Commander is
    // testing arbitrary files. Keep the 7-Zip header scan small in that path.
    UInt64 scan=probe?1048576:8388608;
    if (!input->Open(path)) { wcx_debugf(L"sdk_open input failed"); return nullptr; }
    HRESULT opened=arc->Open(stream,&scan,nullptr);
    if (opened!=S_OK) { wcx_debugf(L"sdk_open arc open failed hr=%08lx",(unsigned long)opened); return nullptr; }
    UInt32 count=0;
    HRESULT numbered=arc->GetNumberOfItems(&count);
    if (numbered!=S_OK || !count || count>500000) { wcx_debugf(L"sdk_open count failed hr=%08lx count=%u",(unsigned long)numbered,count); return nullptr; }
    for (UInt32 i=0;!probe && i<count;i++) {
        using NWindows::NCOM::CPropVariant;
        CPropVariant name,size,dir;
        arc->GetProperty(i,kpidPath,&name);
        arc->GetProperty(i,kpidSize,&size);
        arc->GetProperty(i,kpidIsDir,&dir);
        bool folder=dir.vt==VT_BOOL && dir.boolVal;
        const wchar_t *s=name.vt==VT_BSTR?name.bstrVal:nullptr;
        if (!s || !*s) {
            if (folder) continue;
            if (count!=1) { wcx_debugf(L"sdk_open unnamed count=%u",count); return nullptr; }
            s=L"disk.img";
        }
        UInt64 len=size.vt==VT_UI8?size.uhVal.QuadPart:size.vt==VT_UI4?size.ulVal:0;
            if (!add(state,s,i,len,folder)) { wcx_debugf(L"sdk_open add failed index=%u dir=%d",i,folder); return nullptr; }
    }
    return arc.Detach();
} catch (...) { return nullptr; }
extern "C" int sdk_extract(void *p,unsigned index,void *state,Writer write) try {
    auto cb=new Extract;
    CMyComPtr<IArchiveExtractCallback> callback=cb;
    cb->index=index;
    auto dst=new Output;
    cb->target=dst;
    dst->state=state; dst->writer=write;
    return ((IInArchive*)p)->Extract(&index,1,0,callback)==S_OK && cb->result==0;
} catch (...) { return 0; }
