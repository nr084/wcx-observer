// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// Read-only XZ and TAR readers. XZ decoding is provided by the public-domain
// 7-Zip C decoder linked into the plugin.
#include "Xz.h"

static void *observer_xz_alloc(ISzAllocPtr p,size_t n) {
    (void)p;
    return malloc(n);
}
static void observer_xz_free(ISzAllocPtr p,void *v) {
    (void)p;
    free(v);
}

static int tar_number(const byte *p,size_t n,u64 *value) {
    if (!n) return BAD;
    if (p[0]&0x80) {
        u64 v=p[0]&0x7f;
        for (size_t i=1;i<n;i++) v=(v<<8)|p[i];
        *value=v;
        return 0;
    }
    u64 v=0;
    size_t i=0;
    while (i<n && (p[i]==' ' || p[i]=='\0')) i++;
    for (;i<n && p[i]>='0' && p[i]<='7';i++) {
        if (v>(UINT64_MAX-(p[i]-'0'))/8) return BAD;
        v=v*8+(p[i]-'0');
    }
    while (i<n && (p[i]==' ' || p[i]=='\0')) i++;
    if (i<n) return BAD;
    *value=v;
    return 0;
}

static int tar_text(const byte *p,size_t n,char *out,size_t cap) {
    size_t len=0;
    while (len<n && p[len]) len++;
    if (len>=cap) return SMALL;
    memcpy(out,p,len); out[len]=0;
    return 0;
}

static int tar_path_wide(const char *raw,wchar_t *path,size_t cap) {
    if (!raw || !*raw || strlen(raw)>=1024) return BAD;
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw,-1,path,(int)cap);
    if (!n) n=MultiByteToWideChar(CP_ACP,MB_ERR_INVALID_CHARS,raw,-1,path,(int)cap);
    if (!n || wcslen(path)>=cap) return BAD;
    // tree_path performs the component and traversal validation as well.
    return 0;
}

static int tar_checksum(const byte *h) {
    u64 stored=0;
    if (tar_number(h+148,8,&stored)) return 0;
    u64 sum=0;
    for (unsigned i=0;i<512;i++) sum+=i>=148 && i<156?' ':h[i];
    return sum==stored;
}

static int tar_pax(const byte *data,size_t size,char *path,size_t pathcap,u64 *override_size) {
    size_t pos=0;
    while (pos<size) {
        size_t end=pos;
        while (end<size && data[end]!='\n') end++;
        if (end==size || end-pos<3) return BAD;
        u64 length=0;
        size_t i=pos;
        while (i<end && data[i]>='0' && data[i]<='9') {
            length=length*10+data[i]-'0';
            if (length>size-pos) return BAD;
            i++;
        }
        if (i==pos || !length || pos+length>size || data[pos+length-1]!='\n') return BAD;
        if (i>=end || data[i]!=' ') return BAD;
        const byte *record=data+i+1;
        size_t record_len=(size_t)(pos+length-i-2);
        const byte *eq=memchr(record,'=',record_len);
        if (eq && eq>record) {
            size_t key=(size_t)(eq-record);
            const byte *value=eq+1;
            size_t value_len=record_len-key-1;
            if (key==4 && !memcmp(record,"path",4)) {
                if (value_len>=pathcap) return SMALL;
                memcpy(path,value,value_len); path[value_len]=0;
            } else if (key==4 && !memcmp(record,"size",4)) {
                u64 v=0;
                if (!value_len || value_len>20) return BAD;
                for (size_t j=0;j<value_len;j++) {
                    if (value[j]<'0' || value[j]>'9' || v>(UINT64_MAX-(value[j]-'0'))/10) return BAD;
                    v=v*10+value[j]-'0';
                }
                *override_size=v;
            }
        }
        pos+=(size_t)length;
    }
    return 0;
}

static int tar_index(Archive *a) {
    byte h[512];
    wcx_debugf(L"tar begin length=%llu",(unsigned long long)a->length);
    if (a->length<512 || !read_at(a,0,h,sizeof h) || !tar_checksum(h)) return UNKNOWN;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    u64 pos=0;
    char pending_path[1024]={0};
    char pending_link[1024]={0};
    char pax_path[1024]={0};
    u64 pax_size=UINT64_MAX;
    unsigned records=0;
    while (pos+512<=a->length) {
        wcx_debugf(L"tar record pos=%llu",(unsigned long long)pos);
        if (!read_at(a,pos,h,sizeof h)) return BAD;
        int zero=1;
        for (unsigned i=0;i<512;i++) if (h[i]) { zero=0; break; }
        if (zero) {
            if (pos+1024<=a->length) {
                byte second[512];
                if (!read_at(a,pos+512,second,sizeof second)) return BAD;
                int second_zero=1;
                for (unsigned i=0;i<512;i++) if (second[i]) { second_zero=0; break; }
                if (!second_zero) return BAD;
            }
            wcx_debugf(L"tar end records=%u",records);
            return records?0:BAD;
        }
        if (!tar_checksum(h)) return BAD;
        u64 size=0;
        if (tar_number(h+124,12,&size)) return BAD;
        if (size>a->length-pos-512) return BAD;
        char name[1024],prefix[156];
        if (tar_text(h,100,name,sizeof name) || tar_text(h+345,155,prefix,sizeof prefix)) return BAD;
        if (prefix[0]) {
            size_t n=strlen(prefix),m=strlen(name);
            if (n+1+m>=sizeof name) return BAD;
            memmove(name+n+1,name,m+1); memcpy(name,prefix,n); name[n]='/';
        }
        char type=(char)h[156];
        if (!type || type=='0') type='0';
        if (type=='L' || type=='K') {
            if (size>=sizeof pending_path || pos+512+size>a->length) return BAD;
            char *dst=type=='L'?pending_path:pending_link;
            if (!read_at(a,pos+512,dst,(size_t)size)) return BAD;
            dst[size?size-1:0]=0;
            pos+=512+((size+511)&~511ULL);
            continue;
        }
        if (type=='x' || type=='g') {
            if (size>1024*1024) return UNSUPPORTED;
            byte *p=malloc((size_t)size+1);
            if (!p || !read_at(a,pos+512,p,(size_t)size)) { free(p); return BAD; }
            p[size]=0;
            pax_path[0]=0; pax_size=UINT64_MAX;
            int err=tar_pax(p,(size_t)size,pax_path,sizeof pax_path,&pax_size);
            free(p);
            if (err) return err;
            pos+=512+((size+511)&~511ULL);
            continue;
        }
        if (pending_path[0]) { strncpy(name,pending_path,sizeof name-1); name[sizeof name-1]=0; pending_path[0]=0; }
        if (pax_path[0]) { strncpy(name,pax_path,sizeof name-1); name[sizeof name-1]=0; pax_path[0]=0; }
        if (pax_size!=UINT64_MAX) { size=pax_size; pax_size=UINT64_MAX; }
        wchar_t path[1024];
        if (tar_path_wide(name,path,sizeof path/sizeof *path)) return BAD;
        int dir=type=='5';
        if (dir) {
            size_t n=wcslen(path);
            while (n && path[n-1]==L'\\') path[--n]=0;
            if (!tree_path(d,path,1)) return BAD;
        } else if (type=='0' || type=='7') {
            DiscFile *f=tree_path(d,path,0);
            if (!f || add_piece(d,f,pos+512,size)) return BAD;
            f->size=size;
            u64 stamp=0;
            if (!tar_number(h+136,12,&stamp)) f->stamp=stamp;
        }
        records++;
        pos+=512+((size+511)&~511ULL);
        pending_link[0]=0;
    }
    return BAD;
}

static int xz_expand(Archive *a,byte **output,u64 *output_size) {
    const u64 max_output=512ULL*1024*1024;
    wcx_debugf(L"xz expand begin input=%llu",(unsigned long long)a->length);
    if (a->length<6 || a->length>512ULL*1024*1024) return UNSUPPORTED;
    size_t input_size=(size_t)a->length;
    byte *input=malloc(input_size);
    if (!input || !read_at(a,0,input,input_size)) { free(input); return READ_ERR; }
    byte *result=NULL; size_t length=0,capacity=0,pos=0;
    ISzAlloc allocator={observer_xz_alloc,observer_xz_free};
    CXzUnpacker decoder;
    XzUnpacker_Construct(&decoder,&allocator);
    XzUnpacker_Init(&decoder);
    wcx_debugf(L"xz decoder initialized");
    int err=BAD;
    for (unsigned loops=0;loops<1000000;loops++) {
        byte chunk[65536];
        SizeT dst_len=sizeof chunk;
        SizeT src_len=input_size-pos;
        ECoderStatus status=CODER_STATUS_NOT_SPECIFIED;
        wcx_debugf(L"xz before code loop=%u pos=%llu src=%llu",loops,
                   (unsigned long long)pos,(unsigned long long)src_len);
        SRes rc=XzUnpacker_Code(&decoder,chunk,&dst_len,input+pos,&src_len,1,
                                CODER_FINISH_ANY,&status);
        wcx_debugf(L"xz code rc=%d src=%llu dst=%llu status=%d",rc,
                   (unsigned long long)src_len,(unsigned long long)dst_len,status);
        pos+=src_len;
        if (rc!=SZ_OK) break;
        if (dst_len) {
            if ((u64)length+dst_len>max_output) break;
            if (length+dst_len>capacity) {
                size_t next=capacity?capacity*2:65536;
                while (next<length+dst_len) next*=2;
                if (next>max_output) next=(size_t)max_output;
                byte *p=realloc(result,next);
                if (!p) { err=MEMORY; break; }
                result=p; capacity=next;
            }
            memcpy(result+length,chunk,dst_len); length+=dst_len;
        }
        if (XzUnpacker_IsStreamWasFinished(&decoder)) {
            while (pos<input_size && !input[pos]) pos++;
            if (pos==input_size) { err=0; break; }
        }
        if (!src_len && !dst_len) break;
    }
    XzUnpacker_Free(&decoder);
    wcx_debugf(L"xz decoder freed err=%d output=%llu",err,(unsigned long long)length);
    free(input);
    if (err) { free(result); return err; }
    *output=result; *output_size=length;
    return 0;
}

static int xz_open(Archive *a) {
    if (a->length<6) return UNKNOWN;
    byte sig[6];
    static const byte magic[]={0xfd,'7','z','X','Z',0};
    if (!read_at(a,0,sig,sizeof sig) || memcmp(sig,magic,6)) return UNKNOWN;
    if (a->probe) return 0;
    byte *image=NULL; u64 length=0;
    int err=xz_expand(a,&image,&length);
    wcx_debugf(L"xz expanded=%d length=%llu",err,(unsigned long long)length);
    if (err) return err;
    a->image=image;
    a->length=length;
    if (length>=512) {
        err=tar_index(a);
        if (err==0) return 0;
        if (a->disc) { disc_close(a->disc); a->disc=NULL; }
        if (err!=UNKNOWN) { free(a->image); a->image=NULL; return err; }
    }
    wchar_t name[1024];
    const wchar_t *base=wcsrchr(a->path,L'\\');
    base=base?base+1:a->path;
    wcsncpy(name,base,sizeof name/sizeof *name-1); name[sizeof name/sizeof *name-1]=0;
    wchar_t *dot=wcsrchr(name,L'.');
    if (dot && !_wcsicmp(dot,L".xz")) *dot=0;
    if (!name[0]) wcscpy(name,L"data");
    char narrow_name[32];
    if (!WideCharToMultiByte(CP_ACP,0,name,-1,narrow_name,sizeof narrow_name,NULL,NULL))
        return SMALL;
    return part(a,narrow_name,0,length);
}
