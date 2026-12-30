// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#define BZ_EXPORT
#include <bzlib.h>
#include <share.h>

static int isz_read(Disc *d,u64 pos,void *buf,size_t n) {
    byte *dst=buf;
    while (n) {
        unsigned id=pos/d->chunk_size,off=pos%d->chunk_size;
        if (d->cache_id!=id) {
            unsigned type=d->chunks[3*id+2]>>6;
            unsigned size=le(d->chunks+3*id,3)&0x3fffff;
            u64 left=d->bytes-(u64)id*d->chunk_size;
            unsigned want=left<d->chunk_size?(unsigned)left:d->chunk_size;
            d->cache_id=UINT_MAX;
            if (!type) memset(d->chunkbuf,0,want);
            else if (type==1) {
                if (size<want || !read_at(d->a,d->chunk_offsets[id],d->chunkbuf,want)) return 0;
            } else {
                byte *src=malloc(size);
                if (!src) return 0;
                int ok=read_at(d->a,d->chunk_offsets[id],src,size);
                unsigned len=d->chunk_size;
                if (ok && type==2) {
                    uLongf out=len;
                    ok=uncompress(d->chunkbuf,&out,src,size)==Z_OK && out>=want;
                } else if (ok) {
                    if (size>=3 && !memcmp(src,"ISz",3)) memcpy(src,"BZh",3);
                    ok=BZ2_bzBuffToBuffDecompress((char*)d->chunkbuf,&len,(char*)src,size,0,0)==BZ_OK && len>=want;
                }
                free(src);
                if (!ok) return 0;
            }
            d->cache_id=id;
        }
        size_t take=d->chunk_size-off;
        if (take>n) take=n;
        memcpy(dst,d->chunkbuf+off,take);
        dst+=take; pos+=take; n-=take;
    }
    return 1;
}

static int isz_layout(Disc *d,const byte *h) {
    if (h[4]<47 || h[5]!=1 || h[16] || h[34] || le(h+39,4) || le(h+10,2)!=2048) return UNSUPPORTED;
    unsigned count=le(h+25,4),block=le(h+29,4),table=le(h+35,4);
    u64 data=le(h+43,4);
    d->sector=2048;
    d->bytes=le(h+12,4)*2048;
    if (data>d->a->length) return BAD;
    if (!table) { d->base=data; return d->bytes<=d->a->length-data?0:BAD; }
    if (h[33]!=3 || !count || count>4000000 || !block || block>16*1024*1024 || block%2048 ||
        (d->bytes+block-1)/block!=count) return BAD;
    // A type probe only needs the validated IsZ header. Loading a multi-
    // megabyte chunk table and cache here makes malformed ISZ files costly.
    if (d->a->probe && d->a->length>1024*1024) return 0;
    d->chunks=malloc(3*count);
    d->chunk_offsets=malloc(count*sizeof(u64));
    d->chunkbuf=malloc(block);
    if (!d->chunks || !d->chunk_offsets || !d->chunkbuf) return MEMORY;
    if (!read_at(d->a,table,d->chunks,3*count)) return BAD;
    for (unsigned j=0;j<3*count;j++) d->chunks[j]^=(byte)~"IsZ!"[j%4];
    for (unsigned j=0;j<count;j++) {
        unsigned v=le(d->chunks+3*j,3);
        d->chunk_offsets[j]=data;
        if (v>>22) data+=v&0x3fffff;
        if (data>d->a->length) return BAD;
    }
    d->chunk_size=block;
    d->cache_id=UINT_MAX;
    return 0;
}

static int track(Disc *d,u64 base,unsigned sector,unsigned prefix) {
    byte id[6];
    if (base>d->a->length || !sector || !read_at(d->a,base+16ULL*sector+prefix,id,6)) return 0;
    if (memcmp(id+1,"CD001",5) && memcmp(id+1,"BEA01",5)) return 0;
    d->sector=sector;
    d->prefix=prefix;
    d->base=base;
    d->bytes=(d->a->length-base)/sector*2048;
    return 1;
}

static int track_auto(Disc *d,u64 base) {
    return track(d,base,2048,0) || track(d,base,2352,16) || track(d,base,2352,24) ||
           track(d,base,2448,16) || track(d,base,2448,24) || track(d,base,2336,8);
}

static u64 big64(const byte *p) { return ((u64)be(p)<<32)|be(p+4); }

static int nero(Disc *d) {
    Archive *a=d->a;
    byte h[64];
    if (a->length<12 || !read_at(a,a->length-12,h,12)) return UNKNOWN;
    u64 p;
    if (!memcmp(h,"NER5",4)) p=big64(h+4);
    else if (!memcmp(h+4,"NERO",4)) p=be(h+8);
    else return UNKNOWN;
    for (unsigned j=0;j<1024 && read_at(a,p,h,8);j++) {
        unsigned len=be(h+4),step=0,skip=0,at=0;
        p+=8;
        if (len>a->length-p) break;
        if (!memcmp(h,"ETNF",4)) step=20;
        if (!memcmp(h,"ETN2",4)) step=32;
        if (!memcmp(h,"DAOI",4)) { step=30; skip=22; at=22; }
        if (!memcmp(h,"DAOX",4)) { step=42; skip=22; at=26; }
        if (!memcmp(h,"END!",4)) break;
        if (step) for (unsigned k=skip;k+step<=len && k<65536;k+=step) {
            if (!read_at(a,p+k,h,step)) break;
            if (track_auto(d,step==32 || step==42?big64(h+at):be(h+at))) return 0;
        }
        p+=len;
    }
    return UNKNOWN;
}

// Sidecars may reference only a regular file in their own directory.
static FILE *sibling(Archive *a,const wchar_t *leaf,u64 *length) {
    wchar_t path[32768];
    if (!component_ok(leaf) || !GetFullPathNameW(a->path,32768,path,NULL)) return NULL;
    wchar_t *base=wcsrchr(path,L'\\');
    if (!base || base-path+1+wcslen(leaf)>=32768) return NULL;
    wcscpy(base+1,leaf);
    DWORD attr=GetFileAttributesW(path);
    if (attr==INVALID_FILE_ATTRIBUTES || (attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))) return NULL;
    FILE *file=_wfsopen(path,L"rb",_SH_DENYWR);
    if (!file) return NULL;
    if (_fseeki64(file,0,SEEK_END) || _ftelli64(file)<0) { fclose(file); return NULL; }
    *length=_ftelli64(file);
    return file;
}

static int companion(Disc *d,const wchar_t *name,u64 pos) {
    Archive *a=d->a;
    u64 len,oldlen=a->length;
    FILE *old=a->file,*file=sibling(a,name,&len);
    if (!file) return 0;
    a->windows[0].file=a->windows[1].file=NULL;
    a->file=file; a->length=len;
    if (track_auto(d,pos)) { fclose(old); return 1; }
    a->file=old; a->length=oldlen; fclose(file);
    return 0;
}

static int cue_layout(Disc *d) {
    Archive *a=d->a;
    if (a->probe && a->length>256*1024) return UNKNOWN;
    if (a->length>1024*1024 || _fseeki64(a->file,0,SEEK_SET)) return BAD;
    char line[2048];
    wchar_t leaf[256]={0};
    unsigned stride=0;
    while (fgets(line,sizeof line,a->file)) {
        char *p=line+strspn(line," \t");
        if (!memcmp(p,"\xef\xbb\xbf",3)) p+=3;
        if (!_strnicmp(p,"FILE ",5)) {
            p+=5; p+=strspn(p," \t");
            int quoted=*p=='"';
            p+=quoted;
            p[strcspn(p,quoted?"\"":" \t\r\n")]=0;
            stride=0;
            if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,p,-1,leaf,256) &&
                !MultiByteToWideChar(CP_ACP,0,p,-1,leaf,256)) return BAD;
            const wchar_t *ext=wcsrchr(leaf,L'.');
            if (!ext || (_wcsicmp(ext,L".bin") && _wcsicmp(ext,L".img") && _wcsicmp(ext,L".iso"))) leaf[0]=0;
        } else if (!_strnicmp(p,"TRACK ",6)) {
            unsigned id,mode;
            stride=0;
            if (sscanf(p+6,"%u MODE%u/%u",&id,&mode,&stride)!=3 || (mode!=1 && mode!=2)) stride=0;
        } else if (stride && leaf[0] && !_strnicmp(p,"INDEX ",6)) {
            unsigned index,m,s,f;
            if (sscanf(p+6,"%u %u:%u:%u",&index,&m,&s,&f)==4 && index==1 && m<1000 && s<60 && f<75 &&
                (stride==2048 || stride==2352 || stride==2336 || stride==2448) &&
                companion(d,leaf,((m*60ULL+s)*75+f)*stride)) return 0;
        }
    }
    return UNKNOWN;
}

static int special_layout(Disc *d) {
    Archive *a=d->a;
    byte h[96];
    if (extension(a,L".cue")) return cue_layout(d);
    if (!read_at(a,0,h,sizeof h)) return UNKNOWN;
    if (!memcmp(h,"IsZ!",4)) return isz_layout(d,h);
    if (!memcmp(h,"MEDIA DESCRIPTOR",16) && extension(a,L".mds")) {
        const wchar_t *p=wcsrchr(a->path,L'\\');
        p=p?p+1:a->path;
        const wchar_t *slash=wcsrchr(p,L'/');
        if (slash) p=slash+1;
        wchar_t leaf[256];
        if (wcslen(p)>255) return BAD;
        wcscpy(leaf,p);
        wcscpy(wcsrchr(leaf,L'.'),L".mdf");
        u64 session=le(h+80,4);
        if (read_at(a,session,h,24)) {
            u64 table=le(h+20,4);
            unsigned count=h[10];
            for (unsigned i=0;i<count && read_at(a,table+i*80,h,80);i++)
                if (h[4]>=1 && h[4]<=99 && companion(d,leaf,le(h+40,8))) return 0;
        }
        return companion(d,leaf,0)?0:UNKNOWN;
    }
    return nero(d);
}
