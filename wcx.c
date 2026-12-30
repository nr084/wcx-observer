// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include "viewer.h"
#include <share.h>
#include "nested.h"
static int transfer(Archive *,HANDLE);
#include "rpm_stream.h"
#define API __declspec(dllexport)
#pragma pack(push,1)
#define COMMENT_FIELDS void *comment; int capacity,length,state
typedef struct { void *path; int mode,result; COMMENT_FIELDS; } OpenData;
#define EXT(T) T arc[1024],name[1024]; DWORD flags,packed,ph,size,sh,os,crc,date,version,method,attr; COMMENT_FIELDS; char reserved[1024]
typedef struct { EXT(wchar_t); } Wide;
typedef struct { EXT(char); } Extended;
typedef struct {
    char arc[260],name[260];
    DWORD flags,packed,size,os,crc,date,version,method,attr;
    COMMENT_FIELDS;
} Legacy;
#pragma pack(pop)

static wchar_t *wide(const char *s) {
    if (!s) return NULL;
    int n=MultiByteToWideChar(CP_ACP,0,s,-1,NULL,0);
    wchar_t *p=n ? malloc(n*sizeof *p) : NULL;
    if (p && !MultiByteToWideChar(CP_ACP,0,s,-1,p,n)) { free(p); return NULL; }
    return p;
}

int observer_read_at(const Archive *a,u64 pos,void *data,size_t n) {
    return a ? read_at((Archive *)a,pos,data,n) : 0;
}
u64 observer_archive_length(const Archive *a) { return a ? a->length : 0; }
const wchar_t *observer_archive_path(const Archive *a) { return a ? a->path : NULL; }
void observer_ishield_attach(Archive *a,void *context) { if (a) a->ishield=context; }
void *observer_ishield_context(const Archive *a) { return a ? a->ishield : NULL; }
void observer_ishield_set_current(Archive *a,const wchar_t *name,u64 size,u64 packed,
                                  u64 stamp,int is_dir) {
    if (!a || !name) return;
    wcsncpy(a->ishield_name,name,1023);
    a->ishield_name[1023]=0;
    a->size=size;
    a->packed_size=packed;
    a->stamp=stamp;
    a->ishield_dir=is_dir;
}
int observer_ishield_progress(const Archive *a,int amount) {
    return !a || !a->progress || a->progress(NULL,amount);
}

API int WINAPI CloseArchive(Archive *a) {
    if (a) {
        rpm_release(a);
        observer_ishield_close(a);
        disc_close(a->disc);
        if (a->file) fclose(a->file);
        free(a->image);
        free(a->path);
        free(a);
    }
    return 0;
}

static Archive *open_internal(OpenData *d,int probe) {
    if (!d || !d->path) return NULL;
    Archive *a=calloc(1,sizeof *a);
    d->result=MEMORY;
    if (!a) return NULL;
    a->path=_wcsdup(d->path);
    if (a->path) {
        d->result=OPEN_ERR;
        a->file=_wfsopen(a->path,L"rb",_SH_DENYWR);
        if (a->file && !_fseeki64(a->file,0,SEEK_END)) {
            int64_t len=_ftelli64(a->file);
            if (len>=0) {
                a->length=len;
                a->probe=probe;
                a->probe_bytes=32ULL*1024*1024;
                a->probe_ops=0;
                a->probe_start=probe?wcx_ticks():0;
                d->result=identify(a);
                wcx_debugf(L"open probe=%d length=%llu result=%d",probe,
                           (unsigned long long)a->length,d->result);
                if (!d->result) d->result=expand_packages(a);
                if (!d->result) return a;
            }
        }
    }
    CloseArchive(a);
    return NULL;
}

API Archive *WINAPI OpenArchiveW(OpenData *d) { return open_internal(d,0); }

API Archive *WINAPI OpenArchive(OpenData *d) {
    if (!d) return NULL;
    OpenData w={.path=wide(d->path),.mode=d->mode,.result=MEMORY};
    Archive *a=OpenArchiveW(&w);
    d->result=w.result;
    free(w.path);
    return a;
}

static FILETIME timestamp(u64 seconds) {
    ULARGE_INTEGER t;
    t.QuadPart=(seconds+11644473600ULL)*10000000;
    return (FILETIME){t.LowPart,t.HighPart};
}

API int WINAPI ReadHeaderExW(Archive *a,Wide *h) {
    if (!a || !h) return BAD;
    int err=advance(a);
    if (err) return err;
    memset(h,0,offsetof(Wide,comment));
    if (wcslen(a->path)>=1024) return SMALL;
    wcscpy(h->arc,a->path);
    if (a->ishield) wcscpy(h->name,a->ishield_name);
    else if (a->disc) wcscpy(h->name,a->disc->files[a->cursor-1].path);
    else MultiByteToWideChar(CP_ACP,0,a->generated?"info.txt":a->name,-1,h->name,1024);
    h->packed=(DWORD)(a->ishield?a->packed_size:a->size);
    h->size=(DWORD)a->size;
    h->ph=(DWORD)((a->ishield?a->packed_size:a->size)>>32);
    h->sh=(DWORD)(a->size>>32);
    if (a->disc && a->disc->files[a->cursor-1].stored) {
        u64 packed=a->disc->files[a->cursor-1].stored;
        h->packed=(DWORD)packed;
        h->ph=(DWORD)(packed>>32);
    }
    h->attr=(a->ishield && a->ishield_dir) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_ARCHIVE;
    if (a->disc && a->disc->files[a->cursor-1].dir) h->attr=FILE_ATTRIBUTE_DIRECTORY;
    FILETIME utc=timestamp(a->stamp),local;
    WORD date,time;
    if (a->stamp && FileTimeToLocalFileTime(&utc,&local) &&
        FileTimeToDosDateTime(&local,&date,&time)) h->date=((DWORD)date<<16)|time;
    return 0;
}

API int WINAPI ReadHeaderEx(Archive *a,Extended *h) {
    Wide w;
    int err=ReadHeaderExW(a,&w);
    if (err) return err;
    memset(h,0,offsetof(Extended,comment));
    if (!WideCharToMultiByte(CP_ACP,0,w.arc,-1,h->arc,1024,NULL,NULL) ||
        !WideCharToMultiByte(CP_ACP,0,w.name,-1,h->name,1024,NULL,NULL)) return SMALL;
    h->packed=w.packed; h->size=w.size;
    h->ph=w.ph; h->sh=w.sh;
    h->date=w.date;
    h->attr=w.attr;
    return 0;
}

API int WINAPI ReadHeader(Archive *a,Legacy *h) {
    Extended e;
    int err=ReadHeaderEx(a,&e);
    if (err) return err;
    if (e.sh || strlen(e.arc)>=260 || strlen(e.name)>=260) return SMALL;
    memset(h,0,offsetof(Legacy,comment));
    strcpy(h->arc,e.arc);
    strcpy(h->name,e.name);
    h->packed=e.packed; h->size=e.size;
    h->date=e.date;
    h->attr=e.attr;
    return 0;
}

static int transfer(Archive *a,HANDLE out) {
    byte buf[65536];
    DiscFile *f=a->disc?&a->disc->files[a->cursor-1]:NULL;
    if (a->ishield) return observer_ishield_transfer(a,out);
    if (f && a->disc->sdk) return sdk_transfer(a,f,out);
    if (f && f->stream_name) return msi_copy(a,f,out);
    if (f && f->mpq_name) return mpq_copy(a,f,out);
    if (f && f->deferred) return rpm_transfer(a,f,out);
    if (f && f->ha_method) {
        if (f->pieces!=1) return BAD;
        Extent x=a->disc->ext[f->first];
        return observer_ha_decode(a->file,x.pos,(unsigned)f->stored,(unsigned)f->size,
                                  f->ha_method,f->crc,out,
                                  (ObserverHaProgress)a->progress,NULL);
    }
    if (f && f->codec) return unpack_stream(a,out,f);
    unsigned crc=0;
    if (!a->disc && !a->generated && _fseeki64(a->file,a->offset,SEEK_SET)) return READ_ERR;
    for (u64 pos=0;pos<a->size;) {
        DWORD n=a->size-pos>sizeof buf ? sizeof buf : (DWORD)(a->size-pos),done;
        if (a->disc) {
            if (!(f->volume?valve_read(a,f,pos,buf,n):disc_data(a,pos,buf,n))) return READ_ERR;
        } else if (a->generated) memcpy(buf,a->info+pos,n);
        else if (a->image) memcpy(buf,a->image+a->offset+pos,n);
        else if (fread(buf,1,n,a->file)!=n) return READ_ERR;
        if (f && f->ai_header && pos<512)
            for (DWORD i=0;i<n && pos+i<512;i++) buf[i]^=255;
        if (f && f->verify==2) {
            for (DWORD i=0;i<n;i++) crc+=buf[i];
        } else if (f && f->verify) crc=crc32(crc,buf,n);
        if (out && (!WriteFile(out,buf,n,&done,NULL) || done!=n)) return WRITE_ERR;
        if (a->progress && !a->progress(NULL,n)) return CANCEL;
        pos+=n;
    }
    return f && f->verify && crc!=f->crc?BAD:0;
}

API int WINAPI ProcessFileW(Archive *a,int op,const wchar_t *dir,const wchar_t *name) {
    if (!a || !a->ready) return BAD;
    a->ready=0;
    if (!op) return 0;
    if (op==1) return transfer(a,NULL);
    if (op!=2) return UNSUPPORTED;
    if (!name) return CREATE_ERR;
    if (!dir || name[0]==L'\\' || name[0]==L'/' || wcschr(name,L':')) dir=L"";
    size_t n=wcslen(dir),cap=n+wcslen(name)+2;
    wchar_t *path=malloc(cap*sizeof *path);
    if (!path) return MEMORY;
    swprintf(path,cap,L"%ls%ls%ls",dir,n && dir[n-1]!=L'\\'?L"\\":L"",name);
    if ((a->ishield && a->ishield_dir) ||
        (a->disc && a->disc->files[a->cursor-1].dir)) {
        DWORD attr=GetFileAttributesW(path);
        int ok=attr==INVALID_FILE_ATTRIBUTES ? CreateDirectoryW(path,NULL) :
            (attr&FILE_ATTRIBUTE_DIRECTORY) && !(attr&FILE_ATTRIBUTE_REPARSE_POINT);
        free(path);
        return ok?0:CREATE_ERR;
    }
    // Commit by rename in the same directory so cancellation preserves existing files.
    wchar_t *tmp=malloc((cap+48)*sizeof *tmp);
    if (!tmp) { free(path); return MEMORY; }
    // Keep temporary names short even for a 255-character disc filename.
    size_t base=wcslen(path);
    while (base && path[base-1]!=L'\\' && path[base-1]!=L'/' && path[base-1]!=L':') --base;
    memcpy(tmp,path,base*sizeof *tmp);
    HANDLE out=INVALID_HANDLE_VALUE;
    for (int i=0;i<16;i++) {
        swprintf(tmp+base,48,L".wcx-%08lx-%08lx-%d.tmp",GetCurrentProcessId(),GetCurrentThreadId(),i);
        if (!_wcsicmp(tmp,path)) continue;
        out=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        if (out!=INVALID_HANDLE_VALUE || GetLastError()!=ERROR_FILE_EXISTS) break;
    }
    int err=CREATE_ERR;
    if (out!=INVALID_HANDLE_VALUE) {
        err=transfer(a,out);
        FILETIME ft=timestamp(a->stamp);
        if (!err && a->stamp) SetFileTime(out,NULL,NULL,&ft);
        if (!CloseHandle(out) && !err) err=WRITE_ERR;
        if (!err && !MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING)) err=WRITE_ERR;
        if (err && !DeleteFileW(tmp)) err=WRITE_ERR;
    }
    free(tmp);
    free(path);
    return err;
}

API int WINAPI ProcessFile(Archive *a,int op,const char *dir,const char *name) {
    wchar_t *d=wide(dir),*n=wide(name);
    int err=(dir && !d)||(name && !n) ? MEMORY : ProcessFileW(a,op,d,n);
    free(d);
    free(n);
    return err;
}

API void WINAPI SetProcessDataProc(Archive *a,Progress p) {
    if (a && a!=(void*)-1) a->progress=p;
}
API void WINAPI SetProcessDataProcW(Archive *a,Progress p) { SetProcessDataProc(a,p); }
API void WINAPI SetChangeVolProc(Archive *a,void *p) { (void)a; (void)p; }
API void WINAPI SetChangeVolProcW(Archive *a,void *p) { SetChangeVolProc(a,p); }
enum { PK_CAPS_MULTIPLE=4, PK_CAPS_BY_CONTENT=64, PK_CAPS_SEARCHTEXT=128, BACKGROUND_UNPACK=1 };
API int WINAPI GetPackerCaps(void) {
    return PK_CAPS_MULTIPLE|PK_CAPS_BY_CONTENT|PK_CAPS_SEARCHTEXT;
}
API int WINAPI GetBackgroundFlags(void) { return BACKGROUND_UNPACK; }
API BOOL WINAPI CanYouHandleThisFileW(wchar_t *path) {
    OpenData d={.path=path};
    Archive *a=open_internal(&d,1);
    if (!a) return FALSE;
    CloseArchive(a);
    return TRUE;
}
API BOOL WINAPI CanYouHandleThisFile(char *path) {
    wchar_t *s=wide(path);
    BOOL result=CanYouHandleThisFileW(s);
    free(s);
    return result;
}
