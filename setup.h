// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include <Lzma2Dec.h>

static void *lz_alloc(ISzAllocPtr ctx,size_t size) { (void)ctx; return size<=128*1024*1024?malloc(size):NULL; }
static void lz_free(ISzAllocPtr ctx,void *buf) { (void)ctx; free(buf); }
static const ISzAlloc alloc_lz={lz_alloc,lz_free};

static int setup_decode(byte *src,unsigned n,Buffer *out) {
    if (n<2) return 0;
    if (src[0]<=1 && src[1]>=4 && src[1]<=6) return explode_dcl(src,n,out);
    unsigned props=src[0]==0x5d?5:1;
    if (n<props+8 || le(src+props,8)>128*1024*1024) return 0;
    size_t size=(size_t)le(src+props,8),avail=n-props-8;
    ELzmaStatus status;
    out->buf=malloc(size?size:1);
    if (!out->buf) return 0;
    int rc=props==5?LzmaDecode(out->buf,&size,src+13,&avail,src,5,LZMA_FINISH_END,&status,&alloc_lz):
        Lzma2Decode(out->buf,&size,src+9,&avail,src[0],LZMA_FINISH_END,&status,&alloc_lz);
    out->len=(unsigned)size;
    return rc==SZ_OK && size==le(src+props,8);
}

static int setup_item(Disc *d,const wchar_t *path,u64 pos,u64 packed,unsigned crc,DiscFile **item) {
    if (packed>128*1024*1024 || !range_ok(d,pos,packed)) return BAD;
    byte *src=malloc((size_t)packed);
    if (!src) return MEMORY;
    Buffer b={0};
    int ok=read_at(d->a,pos,src,(size_t)packed) && setup_decode(src,(unsigned)packed,&b) &&
           (!crc || crc32(0,b.buf,b.len)==crc);
    free(src);
    DiscFile *f=ok?memory_file(d,path,b.buf,b.len):NULL;
    free(b.buf);
    if (!f) return BAD;
    f->stored=packed;
    if (item) *item=f;
    return 0;
}

typedef struct { const byte *p,*end; int invalid; } Reader;
static u64 number(Reader *r,unsigned n) {
    if (r->invalid || (size_t)(r->end-r->p)<n) { r->invalid=1; return 0; }
    const byte *p=r->p; r->p+=n;
    return n<=8?le(p,n):0;
}
static void short_string(Reader *r,char *s) {
    unsigned n=number(r,1);
    if ((size_t)(r->end-r->p)<n) { r->invalid=1; return; }
    if (s) { memcpy(s,r->p,n); s[n]=0; }
    r->p+=n;
}

static int setup_script(Disc *d,byte *script,size_t size,unsigned version,u64 pos,unsigned adjust) {
    const char *tag=version<=6?"CFileInfo":"CSetupFileData";
    size_t len=strlen(tag),at=8;
    while (at+len<=size && (le(script+at-2,2)!=len || memcmp(script+at,tag,len))) at++;
    if (at+len>size) return UNKNOWN;
    unsigned count=le(script+at-8,2),width=version>=8?8:4;
    Reader r={script+at+len,script+size,0};
    if (version>=7) number(&r,5);
    for (unsigned i=0;i<count && !r.invalid;i++) {
        char file[256]={0},folder[256]={0};
        if (version==6) number(&r,4);
        for (unsigned j=0;j<(version>=7?6u:4u);j++) short_string(&r,j==1?file:NULL);
        number(&r,version>=7?2:1);
        u64 sizeOut=number(&r,width);
        number(&r,version>=8?62:38);
        short_string(&r,folder);
        number(&r,version>=7?10+adjust:5);
        for (unsigned j=0;j<(version>=7?5u:3u);j++) short_string(&r,NULL);
        number(&r,1); short_string(&r,NULL);
        if (version<=6) { number(&r,5); short_string(&r,NULL); number(&r,1); }
        else number(&r,8);
        short_string(&r,NULL); number(&r,3);
        int compressed=(int)number(&r,1);
        number(&r,2);
        if (version>=7) {
            number(&r,10);
            unsigned skip=number(&r,2);
            number(&r,skip*2); short_string(&r,NULL); number(&r,2);
            short_string(&r,NULL); short_string(&r,NULL);
            unsigned packages=number(&r,2);
            for (unsigned j=0;j<packages && !r.invalid;j++) short_string(&r,NULL);
            short_string(&r,NULL);
        } else if (version==6) { number(&r,6); short_string(&r,NULL); number(&r,2); }
        else number(&r,15);
        u64 stored=number(&r,width);
        unsigned crc=number(&r,4);
        number(&r,version>=7?8:39);
        if (r.invalid || !range_ok(d,pos,stored) || !file[0]) return BAD;
        wchar_t name[256],dir[256],path[600];
        if (!MultiByteToWideChar(CP_ACP,0,file,-1,name,256) || !component_ok(name) ||
            !MultiByteToWideChar(CP_ACP,0,folder,-1,dir,256)) return BAD;
        wchar_t *leaf=wcsrchr(dir,L'\\');
        if (leaf) memmove(dir,leaf+1,(wcslen(leaf+1)+1)*sizeof *dir);
        swprintf(path,600,L"Files\\%ls\\%ls",component_ok(dir)?dir:L"Root",name);
        if (compressed) {
            if (setup_item(d,path,pos,stored,crc,NULL)) return BAD;
        } else if (stored!=sizeOut || compressed_file(d,path,pos,stored,stored,0,crc,crc!=0)) return BAD;
        pos+=stored;
    }
    return r.invalid?BAD:0;
}

static int setup_factory(Disc *d,u64 pos,unsigned version) {
    byte h[288];
    unsigned width=version>=8?8:4,field=version>=8?264:version==5?16:260;
    pos+=version>=8?26:version==7?9:8;
    if (version>=7) {
        if (!read_at(d->a,pos,h,width)) return BAD;
        u64 n=le(h,width);
        pos+=width;
        if (n>64*1024*1024 || !range_ok(d,pos,n)) return BAD;
        if (d->a->probe) return n && range_ok(d,pos,n+4)?0:BAD;
        byte *stub=malloc((size_t)n);
        if (!stub || !read_at(d->a,pos,stub,(size_t)n)) { free(stub); return BAD; }
        for (unsigned j=0;j<2000 && j<n;j++) stub[j]^=7;
        DiscFile *f=memory_file(d,L"irsetup.exe",stub,(size_t)n);
        free(stub);
        if (!f) return MEMORY;
        pos+=n;
        if (version>=8 && read_at(d->a,pos,h,8) && le(h,4)>1000) {
            n=le(h,8); pos+=8;
            if (compressed_file(d,L"lua5.1.dll",pos,n,n,0,0,0)) return BAD;
            pos+=n;
        }
    }
    if (!read_at(d->a,pos,h,4)) return BAD;
    unsigned count=le(h,4);
    if (!count || count>10000) return BAD;
    if (d->a->probe) return range_ok(d,pos+4,field+width+4)?0:BAD;
    pos+=4;
    byte *script=NULL;
    size_t length=0;
    for (unsigned i=0;i<count;i++) {
        unsigned header=field+width+4+(version>=8?4:0);
        if (!read_at(d->a,pos,h,header) || !memchr(h,0,field)) return BAD;
        wchar_t name[300];
        if (!MultiByteToWideChar(CP_ACP,0,(char*)h,-1,name,300)) return BAD;
        u64 n=le(h+field,width);
        unsigned crc=le(h+field+width,4);
        pos+=header;
        DiscFile *f;
        if (setup_item(d,name,pos,n,crc,&f)) return BAD;
        if (!_wcsicmp(name,L"irsetup.dat")) { script=f->data; length=(size_t)f->size; }
        pos+=n;
    }
    if (script && pos<d->bytes) {
        unsigned before=d->count;
        int err=setup_script(d,script,length,version,pos,0);
        if (err && version>=8 && before==d->count) err=setup_script(d,script,length,version,pos,1);
        if (err) return compressed_file(d,L"payload.bin",pos,d->bytes-pos,d->bytes-pos,0,0,0);
    }
    return 0;
}
