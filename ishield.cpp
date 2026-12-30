// InstallShield cabinet and self-extracting archive reader.
//
// The InstallShield readers live in a separate C++ translation unit so the
// WCX core can keep its C ABI. The implementation deliberately bounds every
// offset before touching an input file. InstallShield data is untrusted input.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <algorithm>
#include <cctype>
#include <cwctype>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

#include <zlib.h>
extern "C" {
#include <blast.h>
}
#undef local
#include "debug.h"
#include "ishield_api.h"

enum { IS_END=10, IS_MEMORY=11, IS_BAD=12, IS_UNKNOWN=14, IS_READ=18,
       IS_WRITE=19, IS_CANCEL=21 };

typedef unsigned char byte;
typedef uint64_t u64;

struct Entry {
    std::wstring path;
    u64 offset=0, packed=0, size=0, stamp=0;
    unsigned volume=0, kind=0, type=0, chunk=0, file_index=UINT_MAX;
    bool compressed=false, split=false, directory=false, unicode=false;
};
struct GroupRange {
    unsigned first=0, last=0;
    std::wstring name;
};

struct Context {
    std::vector<Entry> files;
    std::vector<GroupRange> groups;
    std::unordered_set<std::wstring> names;
    std::wstring source;
    std::wstring volume_pattern;
    u64 length=0;
    size_t cursor=0;
    unsigned version=0;
    unsigned volume_base=0;
    bool volume_external=false;
    int kind=0;
};

static unsigned u16le(const byte *p) { return (unsigned)p[0] | ((unsigned)p[1]<<8); }
static uint32_t u32le(const byte *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) |
        ((uint32_t)p[3]<<24);
}
static uint64_t u64le(const byte *p) {
    return (uint64_t)u32le(p) | ((uint64_t)u32le(p+4)<<32);
}
static bool range(u64 length,u64 pos,u64 size) {
    return pos<=length && size<=length-pos;
}
static bool read_at(const Archive *a,u64 pos,void *buf,size_t size) {
    return observer_read_at(a,pos,buf,size)!=0;
}
static bool read_u16(const Archive *a,u64 pos,unsigned &v) {
    byte b[2]; if (!read_at(a,pos,b,2)) return false; v=u16le(b); return true;
}
static bool read_u32(const Archive *a,u64 pos,uint32_t &v) {
    byte b[4]; if (!read_at(a,pos,b,4)) return false; v=u32le(b); return true;
}
static bool valid_component(const std::wstring &s) {
    if (s.empty() || s.size()>255 || s.back()==L'.' || s.back()==L' ' ||
        s.find_first_of(L":*?\"<>|/\\")!=std::wstring::npos) return false;
    for (wchar_t c:s) if (c<32) return false;
    std::wstring base=s.substr(0,s.find(L'.'));
    while (!base.empty() && base.back()==L' ') base.pop_back();
    if (!_wcsicmp(base.c_str(),L"CON") || !_wcsicmp(base.c_str(),L"AUX") ||
        !_wcsicmp(base.c_str(),L"NUL") || !_wcsicmp(base.c_str(),L"PRN")) return false;
    if (base.size()==4 && (!_wcsnicmp(base.c_str(),L"COM",3) ||
        !_wcsnicmp(base.c_str(),L"LPT",3)) &&
        wcschr(L"0123456789¹²³",base[3])) return false;
    return true;
}
static bool normalise_path(const std::string &raw,std::wstring &result) {
    int n=MultiByteToWideChar(CP_ACP,MB_ERR_INVALID_CHARS,raw.data(),(int)raw.size(),NULL,0);
    if (n<=0 || n>=1024) return false;
    std::wstring w((size_t)n,L'\0');
    if (!MultiByteToWideChar(CP_ACP,MB_ERR_INVALID_CHARS,raw.data(),(int)raw.size(),&w[0],n)) return false;
    for (wchar_t &c:w) if (c==L'/') c=L'\\';
    if (w.empty() || w[0]==L'\\' || w.find(L':')!=std::wstring::npos) return false;
    result.clear();
    size_t at=0;
    while (at<w.size()) {
        size_t end=w.find(L'\\',at);
        std::wstring part=w.substr(at,end==std::wstring::npos?w.size()-at:end-at);
        if (!part.empty()) {
            if (part==L"." || part==L".." || !valid_component(part)) return false;
            if (!result.empty()) result.push_back(L'\\');
            result+=part;
        }
        if (end==std::wstring::npos) break;
        at=end+1;
    }
    return !result.empty() && result.size()<1024;
}
static bool normalise_wide(const wchar_t *raw,std::wstring &result) {
    if (!raw) return false;
    std::wstring w(raw);
    if (w.empty() || w.size()>=1024 || w[0]==L'\\' || w.find(L':')!=std::wstring::npos) return false;
    for (wchar_t &c:w) if (c==L'/') c=L'\\';
    result.clear(); size_t at=0;
    while (at<w.size()) {
        size_t end=w.find(L'\\',at);
        std::wstring part=w.substr(at,end==std::wstring::npos?w.size()-at:end-at);
        if (!part.empty()) {
            if (part==L"." || part==L".." || !valid_component(part)) return false;
            if (!result.empty()) result.push_back(L'\\');
            result+=part;
        }
        if (end==std::wstring::npos) break;
        at=end+1;
    }
    return !result.empty();
}
static void add_parent_dirs(Context &c,const std::wstring &path) {
    size_t at=path.find(L'\\');
    while (at!=std::wstring::npos) {
        std::wstring dir=path.substr(0,at);
        if (c.names.insert(dir).second) {
            Entry e; e.path=dir; e.directory=true; c.files.push_back(e);
        }
        at=path.find(L'\\',at+1);
    }
}
static std::wstring group_prefix(const Context &c,unsigned file_index) {
    for (const GroupRange &group:c.groups) {
        if (file_index>=group.first && file_index<=group.last && !group.name.empty()) {
            std::wstring result=L"{"+group.name+L"}";
            if (valid_component(result)) return result;
        }
    }
    return std::wstring();
}
static bool add_entry(Context &c,const std::wstring &path,u64 off,u64 packed,u64 size,
                      unsigned kind,unsigned type,unsigned volume,bool compressed,
                      u64 stamp,bool directory=false,unsigned chunk=0,bool unicode=false,
                      unsigned file_index=UINT_MAX) {
    if (path.empty() || c.files.size()>=500000) return false;
    if (!directory && (!packed && size)) return false;
    add_parent_dirs(c,path);
    if (!c.names.insert(path).second) return true;
    Entry e; e.path=path; e.offset=off; e.packed=packed; e.size=size; e.kind=kind;
    e.type=type; e.volume=volume; e.compressed=compressed; e.stamp=stamp;
    e.directory=directory; e.chunk=chunk; e.unicode=unicode; e.file_index=file_index;
    c.files.push_back(e);
    return true;
}
static unsigned major_version(uint32_t v) {
    if ((v>>24)==1) return (v>>12)&15;
    if ((v>>24)==2 || (v>>24)==4) {
        unsigned n=v&0xffff; return n?n/100:0;
    }
    return 0;
}
static u64 dos_seconds(unsigned date,unsigned time) {
    if (!date && !time) return 0;
    FILETIME local_time,utc_time;
    if (!DosDateTimeToFileTime((WORD)date,(WORD)time,&local_time) ||
        !LocalFileTimeToFileTime(&local_time,&utc_time)) return 0;
    ULARGE_INTEGER x; x.LowPart=utc_time.dwLowDateTime; x.HighPart=utc_time.dwHighDateTime;
    const uint64_t epoch=11644473600ULL*10000000ULL;
    return x.QuadPart>epoch?(x.QuadPart-epoch)/10000000ULL:0;
}
static u64 pe_overlay(const Archive *a,u64 &end) {
    u64 length=observer_archive_length(a); end=length;
    byte dos[64]; uint32_t pe=0;
    if (!read_at(a,0,dos,sizeof dos) || memcmp(dos,"MZ",2) || !read_u32(a,0x3c,pe) ||
        !range(length,pe,24) ) return 0;
    byte h[40]; if (!read_at(a,pe,h,40) || memcmp(h,"PE\0\0",4)) return 0;
    unsigned sections=u16le(h+6),optional=u16le(h+20);
    if (!sections || sections>128 || !range(length,(u64)pe+24,optional) ||
        !range(length,(u64)pe+24+optional,(u64)sections*40)) return 0;
    u64 overlay=0; byte s[40];
    for (unsigned i=0;i<sections;i++) {
        if (!read_at(a,(u64)pe+24+optional+40ULL*i,s,40)) return 0;
        u64 at=u32le(s+20),n=u32le(s+16);
        if (!range(length,at,n)) return 0;
        overlay=std::max(overlay,at+n);
    }
    unsigned cert=(optional>=2 && u16le(h+24)==0x20b)?144:128;
    if (optional>=cert+8) {
        byte dir[8]; if (read_at(a,(u64)pe+24+cert,dir,8)) {
            u64 at=u32le(dir),n=u32le(dir+4);
            if (at && n && range(length,at,n)) end=at;
        }
    }
    return overlay<end?overlay:0;
}
static bool read_string_a(const std::vector<byte> &b,u64 off,std::string &s) {
    if (off>=b.size()) return false;
    size_t p=(size_t)off, e=p;
    while (e<b.size() && b[e]) ++e;
    if (e==b.size() || e-p>4095) return false;
    s.assign((const char*)b.data()+p,e-p); return true;
}
static bool read_string_w(const std::vector<byte> &b,u64 off,std::wstring &s) {
    if (off>=b.size() || (off&1)) return false;
    size_t p=(size_t)off,e=p;
    while (e+1<b.size() && (b[e] || b[e+1])) e+=2;
    if (e+1>=b.size() || (e-p)/2>4095) return false;
    s.clear();
    for (size_t q=p;q<e;q+=2) s.push_back((wchar_t)u16le(b.data()+q));
    return true;
}
static FILE *open_volume_file(const Context &c,unsigned physical) {
    if (c.volume_pattern.empty()) return nullptr;
    wchar_t path[4096];
    if (_snwprintf(path,4096,c.volume_pattern.c_str(),physical)<0) return nullptr;
    FILE *f=_wfopen(path,L"rb"); if (!f) return nullptr;
    byte h[8]={0};
    bool ok=fread(h,1,sizeof h,f)==sizeof h && u32le(h)==0x28635349 &&
            major_version(u32le(h+4))==c.version;
    if (!ok) { fclose(f); return nullptr; }
    return f;
}

static FILE *open_volume(const Context &c,unsigned volume) {
    unsigned physical=volume+c.volume_base;
    FILE *f=open_volume_file(c,physical);
    // Some old header-based IS6 packages use zero-based descriptors while the
    // reference reader uses the physical volume number directly. Preserve that
    // compatibility only when the direct zero volume is absent or invalid.
    if (!f && c.version>=6 && c.volume_external && c.volume_base==0 && volume==0)
        f=open_volume_file(c,1);
    return f;
}

static bool read_volume(const Context &c,const Archive *a,unsigned volume,u64 pos,void *buf,size_t n) {
    if (!n) return true;
    if (volume==0 && !c.volume_external && range(observer_archive_length(a),pos,n))
        return read_at(a,pos,buf,n);
    FILE *f=open_volume(c,volume); if (!f) return false;
    bool ok=!_fseeki64(f,pos,SEEK_SET) && fread(buf,1,n,f)==n;
    fclose(f); return ok;
}

static bool volume_length(const Context &c,const Archive *a,unsigned volume,u64 &length) {
    if (volume==0 && !c.volume_external) {
        length=observer_archive_length(a); return true;
    }
    FILE *f=open_volume(c,volume); if (!f) return false;
    bool ok=!_fseeki64(f,0,SEEK_END);
    int64_t n=ok?_ftelli64(f):-1;
    fclose(f);
    if (n<0) return false;
    length=(u64)n;
    return true;
}

// A file can continue in the next cabinet volume. The volume header carries
// the first and last data offsets for that continuation. This mirrors the
// reference reader while keeping all I/O bounded to the requested entry.
static bool volume_header(const Context &c,const Archive *a,unsigned volume,
                          unsigned &first,unsigned &last,u64 &first_offset,u64 &last_offset) {
    if (c.volume_pattern.empty()) return false;
    byte h[0x54]={0};
    size_t header_size=c.version==5?0x3c:0x54;
    if (!read_volume(c,a,volume,0,h,header_size)) return false;
    // A missing or unrelated neighbour must never be treated as a cabinet
    // continuation.  This also avoids consuming an arbitrary similarly named
    // file when an archive is opened from a network share.
    unsigned header_major=major_version(u32le(h+4));
    if (!header_major && c.version==5) header_major=5;
    if (u32le(h)!=0x28635349 || header_major!=c.version) return false;
    first=u32le(h+0x1c); last=u32le(h+0x20);
    first_offset=c.version==5?u32le(h+0x24):u64le(h+0x24);
    last_offset=c.version==5?u32le(h+0x30):u64le(h+0x3c);
    return true;
}
static bool volume_contains(const Context &c,const Archive *a,unsigned volume,unsigned file_index) {
    unsigned first=0,last=0; u64 first_offset=0,last_offset=0;
    return volume_header(c,a,volume,first,last,first_offset,last_offset) &&
           file_index>=first && file_index<=last;
}
static bool volume_data_offset(const Context &c,const Archive *a,unsigned volume,
                               unsigned file_index,u64 &offset) {
    unsigned first=0,last=0; u64 first_offset=0,last_offset=0;
    if (!volume_header(c,a,volume,first,last,first_offset,last_offset)) return false;
    if (file_index==last && last_offset && last_offset!=0x7fffffffULL)
        offset=last_offset;
    else if (file_index==first && first_offset)
        offset=first_offset;
    else if (first==last && file_index==first && last_offset)
        offset=last_offset;
    else return false;
    u64 length=0;
    return volume_length(c,a,volume,length) && offset<length;
}

static bool read_entry_volume(const Context &c,const Archive *a,const Entry &e,
                              std::vector<byte> &data) {
    u64 archive_length=observer_archive_length(a);
    unsigned volume=e.volume;
    // IS5 keeps no volume number in the file descriptor. Locate the first
    // volume whose header owns this file before reading any payload bytes.
    if (c.version==5 && e.file_index!=UINT_MAX && volume==0) {
        bool found=false;
        for (unsigned candidate=0;candidate<10000;candidate++) {
            u64 candidate_length=0;
            if (!volume_length(c,a,candidate,candidate_length)) break;
            if (volume_contains(c,a,candidate,e.file_index)) {
                volume=candidate; found=true; break;
            }
        }
        if (!found) return false;
    }
    u64 length=0;
    if (!volume_length(c,a,volume,length)) return false;
    bool split=e.split;
    if (!split && (e.offset>length || e.packed>length-e.offset)) split=true;
    if (!split)
        return read_volume(c,a,volume,e.offset,data.data(),data.size());
    u64 remain=e.packed,pos=e.offset;
    size_t out=0;
    if (!volume_data_offset(c,a,volume,e.file_index,pos)) return false;
    for (unsigned hops=0; remain && hops<100000; hops++) {
        if (!volume_length(c,a,volume,length) || pos>=length) return false;
        u64 available=length-pos;
        u64 take=available<remain?available:remain;
        if (!take || take>SIZE_MAX-out || !read_volume(c,a,volume,pos,data.data()+out,(size_t)take))
            return false;
        out+=(size_t)take; remain-=take;
        if (!remain) break;
        ++volume; pos=0;
        if (!volume_data_offset(c,a,volume,e.file_index,pos)) return false;
    }
    return !remain && out==data.size();
}
static std::wstring make_volume_pattern(const wchar_t *path) {
    if (!path) return std::wstring();
    std::wstring p(path); size_t dot=p.find_last_of(L'.');
    size_t at=dot==std::wstring::npos?p.size():dot;
    while (at && iswdigit(p[at-1])) --at;
    std::wstring base=p.substr(0,at);
    return base+L"%u.cab";
}
static unsigned volume_base_for(const wchar_t *path,bool &external) {
    external=false;
    if (!path) return 0;
    std::wstring p(path); size_t dot=p.find_last_of(L'.');
    if (dot!=std::wstring::npos && !_wcsicmp(p.c_str()+dot,L".hdr")) external=true;
    size_t at=dot==std::wstring::npos?p.size():dot;
    bool digits=false;
    while (at && iswdigit(p[at-1])) { digits=true; --at; }
    return (external || digits)?1:0;
}

struct BlastInput { const byte *data; unsigned size; };
static unsigned blast_input(void *ctx,unsigned char **p) {
    BlastInput *in=(BlastInput*)ctx; *p=(unsigned char*)in->data; return in->size;
}
struct BlastOutput { std::vector<byte> *data; };
static int blast_output(void *ctx,unsigned char *p,unsigned n) {
    BlastOutput *out=(BlastOutput*)ctx;
    if (out->data->size()>128u*1024u*1024u-n) return 1;
    out->data->insert(out->data->end(),p,p+n); return 0;
}
static bool blast_decode(const std::vector<byte> &in,std::vector<byte> &out) {
    BlastInput src={in.data(),(unsigned)in.size()}; BlastOutput dst={&out};
    unsigned left=src.size; unsigned char *p=(unsigned char*)src.data;
    return blast(blast_input,&src,blast_output,&dst,&left,&p)==0;
}
static bool inflate_window(const byte *src,size_t n,std::vector<byte> &out,u64 expected,int window_bits) {
    z_stream z={0}; if (inflateInit2(&z,window_bits)!=Z_OK) return false;
    z.next_in=(Bytef*)src; z.avail_in=(uInt)std::min<size_t>(n,UINT_MAX);
    byte buf[32768];
    for (;;) {
        z.next_out=buf; z.avail_out=sizeof buf;
        int rc=inflate(&z,z.avail_in?Z_NO_FLUSH:Z_FINISH);
        size_t have=sizeof buf-z.avail_out;
        if (out.size()>128u*1024u*1024u-have) { inflateEnd(&z); return false; }
        out.insert(out.end(),buf,buf+have);
        if (rc==Z_STREAM_END) {
            bool ok=!expected || out.size()==expected;
            inflateEnd(&z); return ok;
        }
        if (rc!=Z_OK && rc!=Z_BUF_ERROR) { inflateEnd(&z); return false; }
        if (!z.avail_in && !have) { inflateEnd(&z); return false; }
    }
}
static bool inflate_raw(const byte *src,size_t n,std::vector<byte> &out,u64 expected) {
    return inflate_window(src,n,out,expected,-MAX_WBITS);
}
static bool inflate_zlib(const byte *src,size_t n,std::vector<byte> &out,u64 expected) {
    return inflate_window(src,n,out,expected,MAX_WBITS);
}
// Old ZData uses one raw deflate stream. The 00 00 FF FF sequences are sync
// flush markers inside that stream and can also occur in compressed payload.
// Treating every marker as a separate stream breaks valid files, so feed the
// complete bounded input to zlib with Z_SYNC_FLUSH.
static bool inflate_old_stream(const byte *src,size_t n,std::vector<byte> &out,u64 expected) {
    z_stream z={0}; if (inflateInit2(&z,-MAX_WBITS)!=Z_OK) return false;
    z.next_in=(Bytef*)src; z.avail_in=(uInt)std::min<size_t>(n,UINT_MAX);
    byte buf[65536]; int rc=Z_OK;
    while (rc==Z_OK) {
        z.next_out=buf; z.avail_out=sizeof buf;
        rc=inflate(&z,Z_SYNC_FLUSH);
        size_t have=sizeof buf-z.avail_out;
        if (out.size()>128u*1024u*1024u-have) { inflateEnd(&z); return false; }
        if (expected && out.size()+have>expected) { inflateEnd(&z); return false; }
        out.insert(out.end(),buf,buf+have);
        if (expected && out.size()==expected) { inflateEnd(&z); return true; }
        if (rc==Z_BUF_ERROR && !z.avail_in) break;
    }
    inflateEnd(&z);
    return (rc==Z_STREAM_END || (rc==Z_BUF_ERROR && !z.avail_in)) &&
           (!expected || out.size()==expected);
}
// Some IS6 writers terminate each raw-deflate block with the four-byte sync
// marker used by the reference reader. Decode each bounded chunk with Z_BLOCK
// when the continuous-stream interpretation above is rejected.
static bool inflate_old_chunks(const byte *src,size_t n,std::vector<byte> &out,u64 expected) {
    static const byte marker[]={0x00,0x00,0xff,0xff};
    size_t pos=0;
    while (pos<n) {
        size_t block=n;
        for (size_t i=pos;i+sizeof marker<=n;i++) {
            if (!memcmp(src+i,marker,sizeof marker)) { block=i; break; }
        }
        if (block==n || block==pos) return false;
        z_stream z={0};
        if (inflateInit2(&z,-MAX_WBITS)!=Z_OK) return false;
        z.next_in=(Bytef*)(src+pos);
        z.avail_in=(uInt)std::min<size_t>(block-pos,UINT_MAX);
        byte buf[65536]; int rc=Z_OK; bool produced=false;
        while (rc==Z_OK) {
            z.next_out=buf; z.avail_out=sizeof buf;
            rc=inflate(&z,Z_BLOCK);
            size_t have=sizeof buf-z.avail_out;
            if (have) produced=true;
            if (out.size()>128u*1024u*1024u-have ||
                (expected && out.size()+have>expected)) {
                inflateEnd(&z); return false;
            }
            out.insert(out.end(),buf,buf+have);
            if (!z.avail_in || rc==Z_BUF_ERROR) break;
        }
        inflateEnd(&z);
        if (!produced || (rc!=Z_OK && rc!=Z_STREAM_END && rc!=Z_BUF_ERROR)) return false;
        pos=block+sizeof marker;
    }
    return !expected || out.size()==expected;
}
static bool inflate_new_blocks(const std::vector<byte> &in,std::vector<byte> &out,u64 expected) {
    size_t p=0;
    while (p+2<=in.size()) {
        unsigned n=u16le(in.data()+p); p+=2;
        if (!n || n>in.size()-p) return false;
        std::vector<byte> block;
        if (!inflate_raw(in.data()+p,n,block,0)) return false;
        if (out.size()>128u*1024u*1024u-block.size()) return false;
        out.insert(out.end(),block.begin(),block.end()); p+=n;
    }
    return p==in.size() && (!expected || out.size()==expected);
}
static bool inflate_old_blocks(const std::vector<byte> &in,std::vector<byte> &out,u64 expected) {
    bool ok=inflate_old_stream(in.data(),in.size(),out,expected);
    if (!ok) wcx_debugf(L"InstallShield old ZData inflate failure bytes=%llu got=%llu expected=%llu",
                        (unsigned long long)in.size(),(unsigned long long)out.size(),
                        (unsigned long long)expected);
    return ok;
}

static bool parse_is3(const Archive *a,Context &c,bool probe) {
    byte h[0x3d]; if (!read_at(a,0,h,sizeof h) || u32le(h)!=0x8c655d13) return false;
    uint64_t length=observer_archive_length(a),archive_size=u32le(h+0x12);
    unsigned files=u16le(h+0x0c), dirs=u16le(h+0x31);
    // The upstream comments label the final fields two bytes late.  With the
    // declared one-byte packing the actual offsets are 0x33 and 0x37.
    u64 dir_off=u32le(h+0x29),file_off=u32le(h+0x33),file_bytes=u32le(h+0x37);
    if (!files || files>500000 || dirs>10000 || (archive_size && archive_size!=length) ||
        !range(length,dir_off,(u64)u32le(h+0x2d)) || !range(length,file_off,file_bytes)) return false;
    std::vector<std::string> dnames;
    u64 p=dir_off,dir_end=dir_off+u32le(h+0x2d);
    for (unsigned i=0;i<dirs;i++) {
        byte d[6]; if (p+6>dir_end || !read_at(a,p,d,6)) return false;
        unsigned desc=u16le(d+2),n=u16le(d+4);
        if (desc<6 || n>desc-6 || p+desc>dir_end) return false;
        std::vector<byte> raw(n); if (n && !read_at(a,p+6,raw.data(),n)) return false;
        std::string s((char*)raw.data(),raw.size()); dnames.push_back(s); p+=desc;
    }
    p=file_off; u64 end=file_off+file_bytes;
    for (unsigned i=0;i<files && p<end;i++) {
        byte f[30]; if (p+30>end || !read_at(a,p,f,30)) return false;
        unsigned desc=u16le(f+23),name_len=f[29],dir=u16le(f+1);
        if (desc<30 || name_len>desc-30 || p+desc>end || dir>=dnames.size()) return false;
        std::vector<byte> raw(name_len); if (name_len && !read_at(a,p+30,raw.data(),name_len)) return false;
        std::string n((char*)raw.data(),raw.size()), full=dnames[dir];
        if (!full.empty()) full+='\\'; full+=n;
        std::wstring path; if (!normalise_path(full,path)) { p+=desc; continue; }
        u64 expanded=u32le(f+3),packed=u32le(f+7),off=u32le(f+11);
        if (!range(length,off,packed)) return false;
        if (!add_entry(c,path,off,packed,expanded,1,0,0,true,
                       dos_seconds(u16le(f+15),u16le(f+17)))) return false;
        p+=desc;
        if (probe) return true;
    }
    return !c.files.empty();
}

static bool parse_cab(const Archive *a,Context &c,bool probe) {
    byte h[0x60]; if (!read_at(a,0,h,sizeof h) || u32le(h)!=0x28635349) return false;
    uint32_t version=u32le(h+4); unsigned major=major_version(version);
    if (!major) major=5;
    if (!(major==5 || (major>=6 && major<=16) || major>=17)) return false;
    bool unicode=major>=17;
    u64 length=observer_archive_length(a),desc_off=u32le(h+0x0c),desc_size=u32le(h+0x10);
    wcx_debugf(L"InstallShield cab-header version=%08X major=%u length=%llu desc_off=%llu desc_size=%llu",
               (unsigned)version,major,(unsigned long long)length,
               (unsigned long long)desc_off,(unsigned long long)desc_size);
    if (!desc_size || desc_size>64u*1024u*1024u || !range(length,desc_off,desc_size)) return false;
    // The probe path must stay responsive on network shares. A descriptor
    // this large is enough evidence after the bounded header validation, and
    // the complete table is still parsed during a normal archive open.
    if (probe && desc_size>1024u*1024u) return true;
    std::vector<byte> desc((size_t)desc_size); if (!read_at(a,desc_off,desc.data(),desc.size())) return false;
    if (desc.size()<0x2c) return false;
    uint32_t dft_rel=u32le(desc.data()+0x0c),dft_size=u32le(desc.data()+0x14);
    if (!dft_size || dft_size>128u*1024u*1024u ||
        !range(length,desc_off+dft_rel,dft_size)) return false;
    if (probe && dft_size>8u*1024u*1024u) return true;
    std::vector<byte> dft((size_t)dft_size);
    if (!read_at(a,desc_off+dft_rel,dft.data(),dft.size())) return false;
    unsigned cdirs=major==5?u32le(desc.data()+0x1c):u16le(desc.data()+0x1c);
    unsigned source_folders=major==5?u16le(desc.data()+0x22):0;
    unsigned cfiles=u32le(desc.data()+0x28);
    uint32_t files_rel=major==5?0:u32le(desc.data()+0x2c);
    wcx_debugf(L"InstallShield cab-tables dft_rel=%u dft_size=%u dirs=%u source_folders=%u files=%u files_rel=%u",
               (unsigned)dft_rel,(unsigned)dft_size,cdirs,source_folders,cfiles,(unsigned)files_rel);
    if (!cfiles || cfiles>500000 || cdirs>100000 || source_folders>100000 ||
        (major==5 && (uint64_t)(cdirs+source_folders+cfiles)*4>dft.size()) ||
        (major>=6 && (uint64_t)files_rel+cfiles*87ull>dft.size())) return false;
    c.source=observer_archive_path(a)?observer_archive_path(a):L"";
    c.volume_pattern=make_volume_pattern(c.source.c_str());
    unsigned legacy_base=volume_base_for(c.source.c_str(),c.volume_external);
    c.version=major; c.kind=major==5?2:3;
    // IS5 descriptors do not carry a volume number and use logical volume 0
    // for the first data cabinet. IS6 stores the physical data%u.cab index in
    // FILEDESC.Volume, matching the Total Observer and unshield readers.
    c.volume_base=major==5?legacy_base:0;
    c.groups.clear();
    // InstallShield stores file groups as linked lists.  The table at 0x3e
    // contains COMPFILEENTRY pointers, rather than FILEGROUPDESC records.
    // Following the links preserves the group boundary used by the reference
    // reader and prevents equal basenames from being flattened together.
    std::set<std::pair<unsigned,unsigned>> seen_groups;
    auto add_group_desc = [&](uint32_t group_off) {
        unsigned first=0,last=0;
        size_t need=major==5?84:34;
        if ((uint64_t)group_off+need>desc.size()) return;
        uint32_t name_off=u32le(desc.data()+group_off);
        if (major==5) {
            first=u32le(desc.data()+group_off+76);
            last=u32le(desc.data()+group_off+80);
        } else {
            // FILESIZE fields are 64-bit and the packed WORD attributes put
            // FirstFile and LastFile at offsets 0x1a and 0x1e.
            first=u32le(desc.data()+group_off+26);
            last=u32le(desc.data()+group_off+30);
        }
        std::wstring name; bool ok=false;
        if (unicode) ok=read_string_w(desc,name_off,name);
        else {
            std::string raw;
            if (read_string_a(desc,name_off,raw)) {
                int n=MultiByteToWideChar(CP_ACP,0,raw.data(),(int)raw.size(),NULL,0);
                if (n>0) {
                    name.assign((size_t)n,L'\0');
                    MultiByteToWideChar(CP_ACP,0,raw.data(),(int)raw.size(),&name[0],n);
                    ok=true;
                }
            }
        }
        if (ok && first<=last && last<cfiles && seen_groups.insert({first,last}).second)
            c.groups.push_back({first,last,name});
    };
    for (unsigned g=0;g<0x47;g++) {
        size_t at=0x3e + 4ULL*g;
        if (at+4>desc.size()) break;
        uint32_t entry_off=u32le(desc.data()+at);
        for (unsigned step=0;entry_off && step<128;step++) {
            if ((uint64_t)entry_off+12>desc.size()) break;
            uint32_t group_off=u32le(desc.data()+entry_off+4);
            uint32_t next=u32le(desc.data()+entry_off+8);
            add_group_desc(group_off);
            if (next==entry_off) break;
            entry_off=next;
        }
    }
    for (unsigned i=0;i<cfiles;i++) {
        const byte *f=nullptr; size_t fsize=0; uint64_t rel=0;
        if (major==5) {
            if ((uint64_t)(cdirs+source_folders+i)*4+4>dft.size()) return false;
            rel=u32le(dft.data()+4ULL*(cdirs+source_folders+i));
            if (rel+46>dft.size()) return false; f=dft.data()+rel; fsize=46;
        } else {
            rel=(uint64_t)files_rel+i*87ull; f=dft.data()+rel; fsize=87;
        }
        unsigned status=major==5?u16le(f+8):u16le(f);
        if ((status&8) || (!major && 0)) continue;
        u64 size=major==5?u32le(f+10):u64le(f+2);
        u64 packed=major==5?u32le(f+14):u64le(f+10);
        u64 off=major==5?u32le(f+38):u64le(f+18);
        unsigned attrs=major==5?u32le(f+18):u32le(f+64); (void)attrs;
        unsigned date=major==5?u16le(f+22):u16le(f+68),time=major==5?u16le(f+26):u16le(f+70);
        unsigned volume=major>=6?u16le(f+85):0;
        unsigned nameoff=major==5?u32le(f):u32le(f+58);
        unsigned di=major==5?u16le(f+4):u16le(f+62);
        if (i<64) wcx_debugf(L"InstallShield entry index=%u status=%u size=%llu packed=%llu offset=%llu volume=%u dir=%u",
                             i,status,(unsigned long long)size,(unsigned long long)packed,
                             (unsigned long long)off,volume,di);
        std::wstring dir,name;
        if ((uint64_t)di*4+4>dft.size()) continue;
        uint32_t diroff=u32le(dft.data()+4ULL*di);
        bool ok=false;
        if (unicode) ok=read_string_w(dft,diroff,dir);
        else { std::string s; ok=read_string_a(dft,diroff,s); if (ok) {
            int n=MultiByteToWideChar(CP_ACP,0,s.data(),(int)s.size(),NULL,0);
            if (n>0) { dir.assign((size_t)n,L'\0'); MultiByteToWideChar(CP_ACP,0,s.data(),(int)s.size(),&dir[0],n); }
        }}
        if (unicode) ok=ok && read_string_w(dft,nameoff,name);
        else { std::string s; ok=ok && read_string_a(dft,nameoff,s); if (ok) {
            int n=MultiByteToWideChar(CP_ACP,0,s.data(),(int)s.size(),NULL,0);
            if (n>0) { name.assign((size_t)n,L'\0'); MultiByteToWideChar(CP_ACP,0,s.data(),(int)s.size(),&name[0],n); }
        }}
        if (!ok || name.empty()) continue;
        std::wstring full=group_prefix(c,i);
        if (!full.empty()) full+=L'\\';
        if (!dir.empty()) { full+=dir; full+=L'\\'; }
        full+=name;
        std::wstring path; if (!normalise_wide(full.c_str(),path)) continue;
        // A split entry legitimately continues in the next cabinet volume.
        // Validate the first-volume offset here and defer the remaining range
        // check to read_entry_volume during extraction.
        bool split=(status&1)!=0;
        // A non-zero IS6 volume has its own file length. Do not compare its
        // offset with data1.cab while opening the directory. The bounded
        // volume reader validates the selected cabinet when the entry is
        // actually extracted.
        bool validate_main=(volume==0 && !c.volume_external && c.version!=5);
        if (!packed || (validate_main && (split ? off>=length : !range(length,off,packed)))) continue;
        unsigned kind=(status&2)?4:((status&4)?c.kind:5);
        if (!add_entry(c,path,off,packed,size,kind,0,volume,(status&4)!=0,
                       dos_seconds(date,time),false,0,unicode,i)) return false;
        c.files.back().split=split;
        if (probe) return true;
    }
    // A few old header-based IS6 packages use zero-based FILEDESC.Volume and
    // omit data0.cab. Select that convention only when every descriptor is
    // zero-based. Real IS6 packages with a data1.cab descriptor keep the
    // physical numbering used by Total Observer.
    if (!probe && c.version>=6 && c.volume_external && c.volume_base==0) {
        bool has_nonzero=false;
        for (const Entry &entry:c.files)
            if (!entry.directory && entry.volume) { has_nonzero=true; break; }
        if (!has_nonzero) {
            FILE *direct=open_volume_file(c,0);
            if (direct) fclose(direct);
            else {
                FILE *legacy=open_volume_file(c,1);
                if (legacy) { fclose(legacy); c.volume_base=1; }
            }
        }
    }
    return !c.files.empty();
}

static bool scan_tag(const Archive *a,u64 begin,u64 end,const char *tag) {
    const size_t overlap=64, block=65536; std::vector<byte> buf(block+overlap);
    size_t taglen=strlen(tag); if (end<begin || !taglen) return false;
    for (u64 pos=begin;pos<end;) {
        size_t n=(size_t)std::min<u64>(block,end-pos);
        if (!read_at(a,pos,buf.data(),n)) return false;
        if (n>=taglen) for (size_t i=0;i+taglen<=n;i++) if (!memcmp(buf.data()+i,tag,taglen)) return true;
        if (n<taglen || pos+n==end) break;
        pos+=n-(taglen-1);
    }
    return false;
}
static bool read_cstr_a(const Archive *a,u64 &pos,u64 end,std::string &s) {
    s.clear(); byte c;
    while (pos<end && s.size()<4095) { if (!read_at(a,pos++,&c,1)) return false; if (!c) return true; s.push_back((char)c); }
    return false;
}
static bool read_cstr_w(const Archive *a,u64 &pos,u64 end,std::wstring &s) {
    s.clear(); byte c[2];
    while (pos+2<=end && s.size()<4095) { if (!read_at(a,pos,c,2)) return false; pos+=2; wchar_t x=(wchar_t)u16le(c); if (!x) return true; s.push_back(x); }
    return false;
}
static bool parse_plain_sfx(const Archive *a,Context &c,u64 overlay,u64 end,bool probe) {
    // The marker is part of the SFX overlay. Avoid scanning the complete PE
    // image when a random executable is tested through Ctrl+PgDn.
    u64 begin=probe && overlay>4u*1024u*1024u?overlay-4u*1024u*1024u:0;
    if (!scan_tag(a,begin,overlay,"InstallShield.Setup") &&
        !(probe && begin &&
          scan_tag(a,0,overlay<1024u*1024u?overlay:1024u*1024u,
                   "InstallShield.Setup"))) return false;
    uint32_t count=0; if (!read_u32(a,overlay,count)) return false;
    bool unicode=count>0 && count<100; u64 pos=overlay+(unicode?4:0); unsigned seen=0;
    while (pos+12<end && (unicode?seen<count:true)) {
        std::string name_a,full_a,version,size_text; std::wstring name_w,full_w; u64 before=pos;
        bool ok=unicode?read_cstr_w(a,pos,end,name_w):read_cstr_a(a,pos,end,name_a);
        if (!ok) break;
        if (unicode) ok=read_cstr_w(a,pos,end,full_w);
        else ok=read_cstr_a(a,pos,end,full_a) && read_cstr_a(a,pos,end,version) && read_cstr_a(a,pos,end,size_text);
        if (unicode) {
            std::wstring wver,wsize; ok=ok && read_cstr_w(a,pos,end,wver) && read_cstr_w(a,pos,end,wsize);
            if (ok) size_text=std::string(wsize.begin(),wsize.end());
        }
        if (!ok) break;
        u64 size=0; char *tail=nullptr; size=strtoull(size_text.c_str(),&tail,10);
        if (!tail || *tail || !size || !range(end,pos,size)) return false;
        std::wstring path;
        if (unicode) path=full_w; else if (!normalise_path(full_a,path)) return false;
        if (unicode && !normalise_wide(path.c_str(),path)) return false;
        if (!add_entry(c,path,pos,size,size,10,0,0,false,0)) return false;
        pos+=size; seen++;
        if (pos<=before) return false;
        if (probe) return true;
    }
    return !c.files.empty() && (!unicode || seen==count);
}

static std::string sfx_key(const char *data,size_t n) {
    static const byte key[]={0xec,0xca,0x79,0xf8}; std::string out;
    for (size_t i=0,k=0;i<n;i++) if (data[i]) { out.push_back((char)(data[i]^key[k])); k=(k+1)%4; }
    return out;
}
static byte swap_nibbles(byte x) { return (byte)((x>>4)|(x<<4)); }
static void decrypt_is_buffer(std::vector<byte> &data) {
    uint32_t seed=0;
    for (byte &value:data) {
        byte rotated=(byte)((value^0xd5)>>2 | (value^0xd5)<<6);
        value=(byte)(rotated-(byte)(seed++%0x47));
    }
}
static bool parse_encoded_sfx(const Archive *a,Context &c,u64 overlay,u64 end,bool probe) {
    byte sig[14]; if (!range(end,overlay,46) || !read_at(a,overlay,sig,14)) return false;
    bool unicode=!memcmp(sig,"ISSetupStream",13), ansi=!memcmp(sig,"InstallShield",13);
    if (!unicode && !ansi) return false;
    unsigned count=0; if (!read_u16(a,overlay+14,count) || !count || count>10000) return false;
    uint32_t type=0; if (!read_u32(a,overlay+16,type)) return false;
    u64 pos=overlay+46;
    for (unsigned i=0;i<count;i++) {
        Entry e; e.kind=11; e.type=type; e.unicode=unicode;
        std::wstring path; uint32_t packed=0; bool compressed=false; size_t namebytes=0;
        if (unicode) {
            byte h[24]; if (!range(end,pos,24) || !read_at(a,pos,h,24)) return false;
            namebytes=u32le(h); e.type=u16le(h+4); packed=u32le(h+10); compressed=u16le(h+22)!=0; pos+=24;
            if (e.type==4) { if (!range(end,pos,24)) return false; pos+=24; }
            if (namebytes<2 || namebytes>4096 || (namebytes&1) || !range(end,pos,namebytes)) return false;
            std::vector<byte> raw(namebytes); if (!read_at(a,pos,raw.data(),raw.size())) return false;
            std::wstring w; for (size_t q=0;q<raw.size();q+=2) w.push_back((wchar_t)u16le(raw.data()+q));
            if (w.empty() || !normalise_wide(w.c_str(),path)) return false; pos+=namebytes;
        } else {
            byte h[312]; if (!range(end,pos,sizeof h) || !read_at(a,pos,h,sizeof h)) return false;
            char name[257]={0}; memcpy(name,h,256); packed=u32le(h+268); compressed=u32le(h+280)!=0; e.type=u32le(h+260);
            if (!normalise_path(name,path)) return false; pos+=sizeof h;
        }
        if (!packed || !range(end,pos,packed)) return false;
        e.offset=pos; e.packed=packed; e.size=packed; e.compressed=compressed;
        e.chunk=e.type==6?1024:0;
        if (!add_entry(c,path,e.offset,e.packed,e.size,e.kind,e.type,0,e.compressed,0,
                       false,e.chunk,unicode)) return false;
        pos+=packed;
        if (probe) return true;
    }
    return !c.files.empty();
}

static bool decode_sfx(const Archive *a,const Context &c,const Entry &e,std::vector<byte> &out) {
    std::vector<byte> in((size_t)e.packed); if (!read_volume(c,a,e.volume,e.offset,in.data(),in.size())) return false;
    if (e.kind==10) { out.swap(in); return true; }
    std::string key;
    if (e.unicode) {
        std::vector<byte> raw; raw.reserve(e.path.size()*2);
        for (wchar_t ch:e.path) { raw.push_back((byte)ch); raw.push_back((byte)(ch>>8)); }
        key=sfx_key((const char*)raw.data(),raw.size());
    } else {
        int n=WideCharToMultiByte(CP_ACP,0,e.path.c_str(),-1,NULL,0,NULL,NULL);
        std::string raw((size_t)std::max(0,n-1),'\0'); if (n>1) WideCharToMultiByte(CP_ACP,0,e.path.c_str(),-1,&raw[0],n,NULL,NULL);
        key=sfx_key(raw.data(),raw.size());
    }
    if (key.empty()) return false;
    size_t k=0,chunk=0; for (byte &v:in) { v=(byte)(swap_nibbles(v)^(byte)key[k++]); if (k==key.size()) k=0; if (e.chunk && ++chunk==e.chunk) { chunk=0;k=0; } }
    if (!e.compressed) { out.swap(in); return true; }
    // Encoded InstallShield SFX entries normally contain a zlib-wrapped
    // stream. Older packages used a raw DEFLATE stream, so keep that bounded
    // fallback after trying the format used by Total Observer.
    bool zlib_ok=inflate_zlib(in.data(),in.size(),out,0);
    wcx_debugf(L"InstallShield sfx-decode type=%u chunk=%u bytes=%llu key=%llu zlib=%d output=%llu",
               e.type,e.chunk,(unsigned long long)in.size(),(unsigned long long)key.size(),
               zlib_ok?1:0,(unsigned long long)out.size());
    if (zlib_ok) return true;
    out.clear();
    bool raw_ok=inflate_raw(in.data(),in.size(),out,0);
    wcx_debugf(L"InstallShield sfx-decode-raw result=%d output=%llu",
               raw_ok?1:0,(unsigned long long)out.size());
    return raw_ok;
}

static int write_data(const Archive *a,HANDLE out,const byte *data,size_t size) {
    for (size_t p=0;p<size;) {
        DWORD n=(DWORD)std::min<size_t>(65536,size-p),done=0;
        if (out && (!WriteFile(out,data+p,n,&done,NULL) || done!=n)) return IS_WRITE;
        if (!observer_ishield_progress(a,(int)n)) return IS_CANCEL;
        p+=n;
    }
    return 0;
}
static int write_data(const Archive *a,HANDLE out,const std::vector<byte> &data) {
    return write_data(a,out,data.data(),data.size());
}
static int copy_entry_stream(const Archive *a,const Context &c,const Entry &e,HANDLE out) {
    if (e.split || !e.packed) return IS_READ;
    u64 length=0; if (!volume_length(c,a,e.volume,length) || !range(length,e.offset,e.packed)) return IS_READ;
    const size_t block=65536; std::vector<byte> data(block); u64 pos=0,produced=0;
    while (pos<e.packed) {
        size_t take=(size_t)std::min<u64>(block,e.packed-pos);
        if (!read_volume(c,a,e.volume,e.offset+pos,data.data(),take)) return IS_READ;
        int result=write_data(a,out,data.data(),take); if (result) return result;
        pos+=take; produced+=take;
    }
    int result=(produced==e.size)?0:IS_READ;
    wcx_debugf(L"InstallShield stream-copy kind=%u type=%u bytes=%llu output=%llu result=%d",
               e.kind,e.type,(unsigned long long)e.packed,(unsigned long long)produced,result);
    return result;
}
static bool sfx_entry_key(const Entry &e,std::string &key) {
    if (e.unicode) {
        std::vector<byte> raw; raw.reserve(e.path.size()*2);
        for (wchar_t ch:e.path) { raw.push_back((byte)ch); raw.push_back((byte)(ch>>8)); }
        key=sfx_key((const char*)raw.data(),raw.size());
    } else {
        int n=WideCharToMultiByte(CP_ACP,0,e.path.c_str(),-1,NULL,0,NULL,NULL);
        if (n<=1) return false;
        std::string raw((size_t)n,'\0');
        if (!WideCharToMultiByte(CP_ACP,0,e.path.c_str(),-1,&raw[0],n,NULL,NULL)) return false;
        raw.resize((size_t)n-1);
        key=sfx_key(raw.data(),raw.size());
    }
    return !key.empty();
}
static void decrypt_sfx_chunk(byte *data,size_t size,const std::string &key,
                              size_t &key_pos,size_t &chunk_pos,unsigned chunk) {
    for (size_t i=0;i<size;i++) {
        data[i]=(byte)(swap_nibbles(data[i])^(byte)key[key_pos++]);
        if (key_pos==key.size()) key_pos=0;
        if (chunk && ++chunk_pos==chunk) { chunk_pos=0; key_pos=0; }
    }
}
static int decrypt_is_stream(const Archive *a,const Context &c,const Entry &e,HANDLE out) {
    if (e.split || !e.packed) return IS_READ;
    u64 length=0; if (!volume_length(c,a,e.volume,length) || !range(length,e.offset,e.packed)) return IS_READ;
    byte data[65536]; u64 pos=0,produced=0; uint32_t seed=0;
    while (pos<e.packed) {
        size_t take=(size_t)std::min<u64>(sizeof data,e.packed-pos);
        if (!read_volume(c,a,e.volume,e.offset+pos,data,take)) return IS_READ;
        for (size_t i=0;i<take;i++) {
            byte rotated=(byte)((data[i]^0xd5)>>2 | (data[i]^0xd5)<<6);
            data[i]=(byte)(rotated-(byte)(seed++%0x47));
        }
        int result=write_data(a,out,data,take); if (result) return result;
        pos+=take; produced+=take;
    }
    return produced==e.size?0:IS_READ;
}
static int decode_sfx_stream(const Archive *a,const Context &c,const Entry &e,HANDLE out) {
    if (e.split || !e.packed) return IS_READ;
    std::string key; if (!sfx_entry_key(e,key)) return IS_READ;
    u64 length=0; if (!volume_length(c,a,e.volume,length) || !range(length,e.offset,e.packed)) return IS_READ;
    const size_t block=65536;
    std::vector<byte> in(block),decoded(block);
    size_t key_pos=0,chunk_pos=0; u64 pos=0,produced=0;
    z_stream z={0};
    if (e.compressed && inflateInit2(&z,MAX_WBITS)!=Z_OK) return IS_READ;
    bool ended=!e.compressed;
    int result=0;
    while (pos<e.packed && result==0) {
        size_t take=(size_t)std::min<u64>(block,e.packed-pos);
        if (!read_volume(c,a,e.volume,e.offset+pos,in.data(),take)) { result=IS_READ; break; }
        decrypt_sfx_chunk(in.data(),take,key,key_pos,chunk_pos,e.chunk);
        if (!e.compressed) {
            result=write_data(a,out,in.data(),take); produced+=take;
            pos+=take;
            continue;
        }
        z.next_in=in.data(); z.avail_in=(uInt)take;
        while (z.avail_in && !ended) {
            z.next_out=decoded.data(); z.avail_out=(uInt)decoded.size();
            int rc=inflate(&z,Z_NO_FLUSH);
            size_t have=decoded.size()-z.avail_out;
            if (have) {
                result=write_data(a,out,decoded.data(),have); produced+=have;
                if (result) break;
            }
            if (rc==Z_STREAM_END) { ended=true; break; }
            if (rc!=Z_OK) { result=IS_READ; break; }
            if (!have && !z.avail_in) break;
        }
        pos+=take;
    }
    if (e.compressed && !result && !ended) {
        z.next_in=NULL; z.avail_in=0;
        for (;;) {
            z.next_out=decoded.data(); z.avail_out=(uInt)decoded.size();
            int rc=inflate(&z,Z_FINISH);
            size_t have=decoded.size()-z.avail_out;
            if (have) {
                result=write_data(a,out,decoded.data(),have); produced+=have;
                if (result) break;
            }
            if (rc==Z_STREAM_END) { ended=true; break; }
            if (rc!=Z_OK && rc!=Z_BUF_ERROR) { result=IS_READ; break; }
            if (!have) { result=IS_READ; break; }
        }
    }
    if (e.compressed) inflateEnd(&z);
    wcx_debugf(L"InstallShield sfx-stream type=%u chunk=%u bytes=%llu key=%llu zlib=%d output=%llu result=%d",
               e.type,e.chunk,(unsigned long long)e.packed,(unsigned long long)key.size(),
               e.compressed?1:0,(unsigned long long)produced,result);
    if (result) return result;
    return e.compressed && !ended ? IS_READ : 0;
}
static bool read_entry_bytes(const Archive *a,const Context &c,const Entry &e,std::vector<byte> &in) {
    if (e.packed>128u*1024u*1024u || e.packed>SIZE_MAX) return false;
    in.resize((size_t)e.packed);
    bool ok=read_entry_volume(c,a,e,in);
    wcx_debugf(L"InstallShield data kind=%u split=%d volume=%u offset=%llu packed=%llu size=%llu read=%d",
               e.kind,e.split?1:0,e.volume,
               (unsigned long long)e.offset,(unsigned long long)e.packed,
               (unsigned long long)e.size,ok?1:0);
    return ok;
}
static int transfer_entry(const Archive *a,const Context &c,const Entry &e,HANDLE out) {
    if (e.directory) return 0;
    if (!e.split && (e.kind==10 || (e.kind==5 && !e.compressed) ||
                     (e.kind==11 && e.type==0)))
        return copy_entry_stream(a,c,e,out);
    if (e.kind==11 && e.type==6 && !e.split) return decode_sfx_stream(a,c,e,out);
    if (e.kind==4 && !e.compressed && !e.split) return decrypt_is_stream(a,c,e,out);
    std::vector<byte> in,outbuf;
    if (!read_entry_bytes(a,c,e,in)) return IS_READ;
    if (e.kind==1) {
        BlastInput src={in.data(),(unsigned)in.size()}; BlastOutput dst={&outbuf};
        unsigned left=src.size; unsigned char *p=(unsigned char*)src.data;
        if (blast(blast_input,&src,blast_output,&dst,&left,&p)!=0 || outbuf.size()!=e.size) return IS_READ;
    } else if (e.kind==2) {
        bool newer=inflate_new_blocks(in,outbuf,e.size);
        if (!newer) outbuf.clear();
        if (!newer && !inflate_old_blocks(in,outbuf,e.size)) {
            outbuf.clear();
            if (!inflate_old_chunks(in.data(),in.size(),outbuf,e.size)) {
                wcx_debugf(L"InstallShield zdata failed bytes=%llu expected=%llu",
                           (unsigned long long)in.size(),(unsigned long long)e.size);
                return IS_READ;
            }
        }
    } else if (e.kind==3) {
        // IS6 uses both ZData layouts. The cabinet reader accepts either layout and
        // selects the matching decoder. Trying the bounded alternatives keeps
        // the probe cheap and handles mixed-version cabinets as well.
        bool newer=inflate_new_blocks(in,outbuf,e.size);
        if (!newer) outbuf.clear();
        if (!newer && !inflate_old_blocks(in,outbuf,e.size)) {
            outbuf.clear();
            if (!inflate_old_chunks(in.data(),in.size(),outbuf,e.size)) return IS_READ;
        }
    } else if (e.kind==11) {
        if (e.type==0) outbuf.swap(in);
        else if (!decode_sfx(a,c,e,outbuf)) return IS_READ;
    } else if (e.kind==4) {
        // InstallShield's uncompressed encrypted entries use the byte
        // transform from the reference reader. Compressed encrypted entries
        // remain deliberately unavailable because the formats combine two
        // independent transforms without a safe recovery path.
        if (e.compressed) return IS_READ;
        decrypt_is_buffer(in); outbuf.swap(in);
    } else outbuf.swap(in);
    return write_data(a,out,outbuf);
}

static void free_context(Archive *a) {
    void *p=observer_ishield_context(a); if (p) delete (Context*)p;
    observer_ishield_attach(a,NULL);
}

extern "C" int observer_ishield_open(Archive *a,int probe,uint64_t overlay,uint64_t end) {
    if (!a) return IS_UNKNOWN;
    Context *c=new Context; c->length=observer_archive_length(a); c->source=observer_archive_path(a)?observer_archive_path(a):L"";
    byte sig[16]={0}; if (!read_at(a,0,sig,sizeof sig)) { delete c; return IS_UNKNOWN; }
    wcx_debugf(L"InstallShield open-attempt probe=%d length=%llu sig=%08X overlay=%llu end=%llu",
               probe,(unsigned long long)c->length,(unsigned)u32le(sig),
               (unsigned long long)overlay,(unsigned long long)end);
    bool ok=false;
    if (!memcmp(sig,"\x13\x5d\x65\x8c",4)) ok=parse_is3(a,*c,probe);
    else if (!memcmp(sig,"ISc(",4)) ok=parse_cab(a,*c,probe);
    else if (!memcmp(sig,"MZ",2)) {
        if (!overlay) overlay=pe_overlay(a,end); else if (!end) end=c->length;
        if (overlay && end>overlay) {
            ok=parse_encoded_sfx(a,*c,overlay,end,probe);
            if (!ok) { c->files.clear(); c->names.clear(); ok=parse_plain_sfx(a,*c,overlay,end,probe); }
        }
    }
    if (!ok) {
        wcx_debugf(L"InstallShield open-result failure probe=%d",probe);
        delete c; return IS_UNKNOWN;
    }
    observer_ishield_attach(a,c);
    wcx_debugf(L"InstallShield open-result probe=%d version=%u entries=%llu kind=%d",
               probe,c->version,(unsigned long long)c->files.size(),c->kind);
    return 0;
}
extern "C" int observer_ishield_next(Archive *a) {
    Context *c=(Context*)observer_ishield_context(a); if (!c) return IS_UNKNOWN;
    if (c->cursor>=c->files.size()) return IS_END;
    const Entry &e=c->files[c->cursor++];
    observer_ishield_set_current(a,e.path.c_str(),e.directory?0:e.size,e.directory?0:e.packed,e.stamp,e.directory?1:0);
    return 0;
}
extern "C" int observer_ishield_transfer(Archive *a,void *out_handle) {
    Context *c=(Context*)observer_ishield_context(a); if (!c || !c->cursor || c->cursor>c->files.size()) return IS_READ;
    return transfer_entry(a,*c,c->files[c->cursor-1],(HANDLE)out_handle);
}
extern "C" void observer_ishield_close(Archive *a) { if (a && observer_ishield_context(a)) free_context(a); }
