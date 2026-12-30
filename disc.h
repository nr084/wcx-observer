// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include <udfread.h>
#include <blockinput.h>
#include <time.h>

typedef struct { u64 pos,size; } Extent;
typedef struct {
    wchar_t *stream_name;
    unsigned sdk_index;
    char *mpq_name;
    unsigned volume;
    u64 external;
    wchar_t *path;
    char *udf_path;
    u64 size,stamp;
    unsigned first,pieces,dir,depth,zshift;
    byte *data;
    unsigned codec,crc,verify,deferred,ai_header,ha_method;
    u64 stored;
} DiscFile;
typedef struct Dmg Dmg;
static void dmg_free(Dmg *);
typedef struct Disc {
    udfread_block_input input; // libudfread callbacks cast this pointer to Disc *
    Dmg *dmg;
    void *sdk;
    HANDLE mpq;
    FILE *volume_file;
    unsigned volume_id;
    Archive *a;
    udfread *udf;
    UDFFILE *stream;
    DiscFile *files;
    unsigned *slots;
    Extent *ext;
    unsigned count,capacity,segments,allocated;
    const wchar_t *recent_parent;
    unsigned recent_depth;
    u64 bytes,names,base;
    unsigned sector,prefix,block,joliet,rr,skip,hs;
    unsigned cso,shift,cache_id;
    byte cache[2048];
    byte *chunks,*chunkbuf,*cpio;
    unsigned chunk_size;
    u64 *chunk_offsets;
    u64 memory;
} Disc;

extern void sdk_close(void *);
static void disc_close(Disc *d) {
    if (d && d->sdk) sdk_close(d->sdk);
    if (!d) return;
    if (d->stream) udfread_file_close(d->stream);
    if (d->mpq) SFileCloseArchive(d->mpq);
    if (d->volume_file) fclose(d->volume_file);
    if (d->udf) udfread_close(d->udf);
    for (unsigned i=0;i<d->count;i++) {
        free(d->files[i].stream_name);
        free(d->files[i].mpq_name);
        free(d->files[i].path);
        free(d->files[i].udf_path);
        free(d->files[i].data);
    }
    free(d->files);
    free(d->slots);
    free(d->ext);
    free(d->cpio);
    dmg_free(d->dmg);
    free(d->chunks);
    free(d->chunkbuf);
    free(d->chunk_offsets);
    free(d);
}

static int range_ok(Disc *d,u64 pos,u64 n) {
    return pos<=d->bytes && n<=d->bytes-pos;
}

// CSO v1: the high bit selects an uncompressed sector.
static int cso_sector(Disc *d,unsigned id) {
    if (d->cache_id==id) return 1;
    byte index[8],compressed[8192];
    if (!read_at(d->a,24+4ULL*id,index,8)) return 0;
    // Promote before shifting. A valid CSO can place its index above 4 GiB
    // when the sector shift is greater than zero.
    u64 lo=((u64)le(index,4)&0x7fffffffULL)<<d->shift;
    u64 hi=((u64)le(index+4,4)&0x7fffffffULL)<<d->shift;
    if (hi<=lo || hi>d->a->length) return 0;
    d->cache_id=UINT_MAX;
    if (index[3]&128) {
        if (hi-lo<2048 || !read_at(d->a,lo,d->cache,2048)) return 0;
    } else {
        if (hi-lo>sizeof compressed || !read_at(d->a,lo,compressed,(size_t)(hi-lo))) return 0;
        z_stream z={0};
        z.next_in=compressed;
        z.avail_in=(unsigned)(hi-lo);
        z.next_out=d->cache;
        z.avail_out=2048;
        if (inflateInit2(&z,-15)!=Z_OK) return 0;
        int rc=inflate(&z,Z_FINISH);
        inflateEnd(&z);
        if (rc!=Z_STREAM_END || z.total_out!=2048) return 0;
    }
    d->cache_id=id;
    return 1;
}

static int dmg_read(Disc *,u64,byte *,size_t);
static int isz_read(Disc *,u64,void *,size_t);
static int disc_read(Disc *d,u64 pos,void *buf,size_t n) {
    if (!range_ok(d,pos,n)) return 0;
    if (d->dmg) return dmg_read(d,pos,buf,n);
    if (d->cpio && pos>=d->a->length) {
        memcpy(buf,d->cpio+(size_t)(pos-d->a->length),n);
        return 1;
    }
    if (d->chunk_size) return isz_read(d,pos,buf,n);
    if (!d->cso && d->sector==2048) return read_at(d->a,d->base+pos,buf,n);
    byte *p=buf;
    while (n) {
        unsigned off=pos%2048;
        size_t take=2048-off;
        if (take>n) take=n;
        if (d->cso) {
            if (!cso_sector(d,(unsigned)(pos/2048))) return 0;
            memcpy(p,d->cache+off,take);
        } else if (!read_at(d->a,d->base+(pos/2048)*d->sector+d->prefix+off,p,take)) return 0;
        p+=take;
        pos+=take;
        n-=take;
    }
    return 1;
}

static int udf_blocks(udfread_block_input *in,uint32_t lba,void *buf,uint32_t n,int flags) {
    (void)flags;
    if (n>UINT32_MAX/2048) return -1;
    return disc_read((Disc*)in,2048ULL*lba,buf,(size_t)n*2048)?(int)n:-1;
}

static uint32_t udf_size(udfread_block_input *in) {
    return (uint32_t)(((Disc*)in)->bytes/2048);
}

static int component_ok(const wchar_t *s) {
    size_t n=wcslen(s);
    if (!n || n>255 || s[n-1]==L'.' || s[n-1]==L' ' || wcspbrk(s,L"\\/:*?\"<>|")) return 0;
    for (size_t i=0;i<n;i++) if (s[i]<32) return 0;
    size_t k=wcscspn(s,L".");
    while (k && s[k-1]==L' ') k--;
    if (k==3 && (!_wcsnicmp(s,L"CON",3) || !_wcsnicmp(s,L"AUX",3) ||
        !_wcsnicmp(s,L"NUL",3) || !_wcsnicmp(s,L"PRN",3))) return 0;
    if (k==4 && (!_wcsnicmp(s,L"COM",3) || !_wcsnicmp(s,L"LPT",3)) &&
        wcschr(L"0123456789¹²³",s[3])) return 0;
    return 1;
}

// Windows extraction usually folds case. Give distinct ISO names distinct targets.
static unsigned path_slot(Disc *d,const wchar_t *path,unsigned mask) {
    wchar_t folded[1024];
    wcscpy(folded,path);
    CharUpperBuffW(folded,(DWORD)wcslen(folded));
    unsigned hash=2166136261u;
    for (const wchar_t *s=folded;*s;s++) hash=(hash^*s)*16777619u;
    unsigned i=hash&mask;
    while (d->slots[i]) {
        const wchar_t *other=d->files[d->slots[i]-1].path;
#ifdef WCX_WINXP
        // Match the exact case folding used by the hash, including non-ASCII names.
        wchar_t key[1024];
        wcscpy(key,other);
        CharUpperBuffW(key,(DWORD)wcslen(key));
        if (!wcscmp(key,folded)) break;
#else
        if (CompareStringOrdinal(other,-1,path,-1,TRUE)==CSTR_EQUAL) break;
#endif
        i=(i+1)&mask;
    }
    return i;
}

static DiscFile *add_file(Disc *d,const wchar_t *parent,const wchar_t *name,unsigned dir,unsigned depth) {
    size_t n=wcslen(parent)+wcslen(name)+2;
    if (depth>96 || n>1024 || d->count>=500000 || (d->names+=n)>32000000) return NULL;
    if (d->count==d->capacity) {
        unsigned cap=d->capacity?d->capacity*2:128;
        DiscFile *p=realloc(d->files,cap*sizeof *p);
        if (!p) return NULL;
        d->files=p;
        free(d->slots);
        d->slots=calloc(2*cap,sizeof(unsigned));
        if (!d->slots) return NULL;
        for (unsigned i=0;i<d->count;i++)
            d->slots[path_slot(d,p[i].path,2*cap-1)]=i+1;
        d->capacity=cap;
    }
    wchar_t path[1024];
    swprintf(path,1024,L"%ls%ls%ls",parent,*parent?L"\\":L"",name);
    unsigned slot=path_slot(d,path,2*d->capacity-1);
    for (unsigned k=0;d->slots[slot];k++) {
        if (k>1024 || n+16>1024 || wcslen(name)>239) return NULL;
        swprintf(path,1024,L"%ls%ls%ls~%u",parent,*parent?L"\\":L"",name,d->count+k);
        slot=path_slot(d,path,2*d->capacity-1);
    }
    DiscFile *f=&d->files[d->count++];
    *f=(DiscFile){.dir=dir,.depth=depth,.first=d->segments};
    f->path=_wcsdup(path);
    if (!f->path) return NULL;
    d->slots[slot]=d->count;
    return f;
}

static int add_piece(Disc *d,DiscFile *f,u64 pos,u64 n) {
    if (!f || (pos!=UINT64_MAX && !range_ok(d,pos,n)) || d->segments>=1000000) return BAD;
    if (d->segments==d->allocated) {
        unsigned cap=d->allocated?2*d->allocated:128;
        Extent *p=realloc(d->ext,cap*sizeof *p);
        if (!p) return MEMORY;
        d->ext=p;
        d->allocated=cap;
    }
    d->ext[d->segments++]=(Extent){pos,n};
    f->pieces++;
    f->size+=n;
    return 0;
}

static int udf_tree(Disc *d,UDFDIR *dir,const wchar_t *parent,const char *prefix,unsigned depth) {
    struct udfread_dirent e;
    while (udfread_readdir(dir,&e)) {
        if (!e.d_name || !strcmp(e.d_name,"..") || !strcmp(e.d_name,".")) continue;
        wchar_t name[256];
        if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,e.d_name,-1,name,256) || !component_ok(name)) continue;
        DiscFile *f=add_file(d,parent,name,e.d_type==UDF_DT_DIR,depth);
        if (!f) return BAD;
        size_t n=strlen(prefix)+strlen(e.d_name)+2;
        f->udf_path=malloc(n);
        if (!f->udf_path) return MEMORY;
        snprintf(f->udf_path,n,"%s/%s",prefix,e.d_name);
        if (f->dir) {
            UDFDIR *sub=udfread_opendir_at(dir,e.d_name);
            if (!sub) return BAD;
            int err=udf_tree(d,sub,f->path,f->udf_path,depth+1);
            udfread_closedir(sub);
            if (err) return err;
        } else {
            UDFFILE *file=udfread_file_openat(dir,e.d_name);
            if (!file) return BAD;
            int64_t size=udfread_file_size(file);
            udfread_file_close(file);
            if (size<0) return BAD;
            f->size=size;
        }
    }
    return 0;
}

typedef struct {
    char nm[1024];
    unsigned len,omit,child,zshift,usize;
} Rock;

// SUSP entries may continue in an out-of-line CE area.
static int susp(Disc *d,Rock *r,const byte *p,unsigned n,unsigned depth) {
    if (depth>4) return BAD;
    while (n>=4 && p[0]) {
        unsigned size=p[2];
        if (size<4 || size>n) return BAD;
        if (!memcmp(p,"ST",2)) break;
        if (!memcmp(p,"NM",2) && size>=5 && !(p[4]&6)) {
            if (r->len+size-5>=sizeof r->nm || memchr(p+5,0,size-5)) return BAD;
            memcpy(r->nm+r->len,p+5,size-5);
            r->len+=size-5;
        } else if (!memcmp(p,"SL",2) || !memcmp(p,"RE",2)) r->omit=1;
        else if (!memcmp(p,"CL",2) && size>=12) r->child=le(p+4,4);
        else if (!memcmp(p,"ZF",2) && size>=16 && !memcmp(p+4,"pz",2)) {
            if (p[6]!=4 || p[7]<12 || p[7]>17) return UNSUPPORTED;
            r->zshift=p[7];
            r->usize=le(p+8,4);
        } else if (!memcmp(p,"CE",2) && size>=28) {
            byte area[8192];
            unsigned bytes=le(p+20,4);
            if (bytes>sizeof area || !disc_read(d,le(p+4,4)*d->block+le(p+12,4),area,bytes)) return BAD;
            return susp(d,r,area,bytes,depth+1);
        }
        p+=size;
        n-=size;
    }
    return 0;
}

static u64 iso_date(const byte *p,int hs) {
    struct tm tm={.tm_year=p[0],.tm_mon=p[1]-1,.tm_mday=p[2],.tm_hour=p[3],.tm_min=p[4],.tm_sec=p[5]};
    if (p[0]<70 || !p[1] || !p[2]) return 0;
    int64_t t=_mkgmtime64(&tm);
    if (!hs) t-=(int8_t)p[6]*900;
    return t>0?(u64)t:0;
}

static int iso_name(Disc *d,const byte *p,Rock *r,wchar_t *name) {
    unsigned n=p[32],su=33+n+!(n&1)+d->skip;
    if (!n || 33+n>p[0]) return BAD;
    if (d->rr && su<p[0]) {
        int err=susp(d,r,p+su,p[0]-su,0);
        if (err) return err;
    }
    if (r->len && MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,r->nm,-1,name,256)) return 0;
    unsigned step=d->joliet?2:1;
    if (n%step) return BAD;
    for (unsigned i=0;i<n;i+=step) {
        name[i/step]=step==2?(p[33+i]<<8)|p[34+i]:p[33+i];
        if (!name[i/step]) return BAD;
    }
    name[n/step]=0;
    wchar_t *semi=wcsrchr(name,L';');
    if (semi && semi[1] && wcsspn(semi+1,L"0123456789")==wcslen(semi+1)) {
        if (!wcscmp(semi,L";1")) *semi=0;
    }
    n=(unsigned)wcslen(name);
    if (n && name[n-1]==L'.') name[n-1]=0;
    return 0;
}

static int iso_dir(Disc *d,const wchar_t *parent,u64 pos,u64 size,unsigned depth) {
    if (!range_ok(d,pos,size) || size>128*1024*1024 || depth>96) return BAD;
    byte sector[2048];
    DiscFile *multi=NULL;
    wchar_t prior[256]={0};
    for (u64 off=0;off<size;off+=2048) {
        unsigned n=size-off<2048?(unsigned)(size-off):2048;
        if (!disc_read(d,pos+off,sector,n)) return BAD;
        for (unsigned i=0;i<n && sector[i];) {
            const byte *p=sector+i;
            if (p[0]<34 || p[0]>n-i) return BAD;
            i+=p[0];
            if (p[32]==1 && p[33]<2) continue;
            unsigned flags=p[d->hs?24:25];
            if ((!p[26])!=(!p[27])) return BAD;
            Rock rock={0};
            wchar_t name[256];
            int err=iso_name(d,p,&rock,name);
            if (err) return err;
            if (rock.omit || !component_ok(name)) continue;
            u64 start=(le(p+2,4)+p[1])*d->block,len=le(p+10,4);
            if (rock.child) {
                byte child[34];
                start=(u64)rock.child*d->block;
                if (!disc_read(d,start,child,34) || child[0]<34 || child[33]) return BAD;
                len=le(child+10,4);
                flags|=2;
            }
            if (multi && (wcscmp(prior,name) || (flags&2))) return BAD;
            DiscFile *f=multi?multi:add_file(d,parent,name,!!(flags&2),depth);
            if (!f || (f->dir && ((flags&128) || start==pos))) return BAD;
            if (p[26]) {
                if (f->dir || rock.zshift) return UNSUPPORTED;
                u64 unit=p[26]*d->block;
                while (len) {
                    u64 take=len<unit?len:unit;
                    if ((err=add_piece(d,f,start,take))) return err;
                    len-=take;
                    start+=unit+p[27]*d->block;
                }
            } else if ((err=add_piece(d,f,start,len))) return err;
            f->stamp=iso_date(p+18,d->hs);
            if (rock.zshift) {
                if (multi || (flags&128) || f->dir) return UNSUPPORTED;
                f->zshift=rock.zshift;
                f->size=rock.usize;
            }
            multi=(flags&128)?f:NULL;
            if (multi) wcscpy(prior,name);
        }
    }
    return multi?BAD:0;
}

// El Torito load lengths are in 512-byte units, not ISO blocks.
static int boot_images(Disc *d,u64 pos) {
    byte cat[2048];
    if (!pos || !disc_read(d,pos,cat,2048) || cat[0]!=1 || cat[30]!=85 || cat[31]!=170) return 0;
    unsigned sum=0;
    for (unsigned i=0;i<32;i+=2) sum+=le(cat+i,2);
    if (sum&65535) return 0;
    unsigned platform=cat[1],left=1,id=0;
    const wchar_t *folder=NULL;
    for (unsigned i=32;i<2048;i+=32) {
        byte *e=cat+i;
        if (e[0]==0x90 || e[0]==0x91) {
            left=le(e+2,2);
            platform=e[1];
            continue;
        }
        if (!left) break;
        left--;
        if (e[0]!=0x88) continue;
        u64 start=le(e+8,4)*2048,size=le(e+6,2)*512;
        if (e[1]>=1 && e[1]<=3) size=(unsigned[]){0,1200,1440,2880}[e[1]]*1024;
        if (!size || !range_ok(d,start,size)) continue;
        if (!id) {
            DiscFile *dir=add_file(d,L"",L"[BOOT]",1,1);
            if (!dir) return MEMORY;
            folder=dir->path;
        }
        wchar_t name[64];
        swprintf(name,64,L"%02u-%ls.img",++id,platform==239?L"EFI":platform?L"Other":L"BIOS");
        int err=add_piece(d,add_file(d,folder,name,0,2),start,size);
        if (err) return err;
    }
    return 0;
}

static int special_layout(Disc *);
static int disc_layout(Disc *d) {
    byte h[24];
    if (!read_at(d->a,0,h,24)) return UNKNOWN;
    int extra=special_layout(d);
    if (extra!=UNKNOWN) return extra;
    if (!memcmp(h,"CISO",4)) {
        d->bytes=le(h+8,8);
        if (h[20]!=1 || h[21]>12 || le(h+16,4)!=2048 || d->bytes%2048 ||
            d->bytes/2048>UINT32_MAX || 28+4*(d->bytes/2048)>d->a->length) return UNSUPPORTED;
        d->cso=1;
        d->shift=h[21];
        d->cache_id=UINT_MAX;
        d->sector=2048;
        return 0;
    }
    static const unsigned layouts[][2]={
        {2048,0},{2352,16},{2352,24},{2336,8},{2448,16},{2448,24},{2336,0}
    };
    for (unsigned gap=0;gap<=150;gap+=150)
    for (size_t i=0;i<sizeof layouts/sizeof *layouts;i++) {
        d->sector=layouts[i][0];
        d->prefix=layouts[i][1];
        d->base=gap*d->sector;
        if (d->base>d->a->length) continue;
        d->bytes=(d->a->length-d->base)/d->sector*2048;
        if (!disc_read(d,32768,h,16)) continue;
        d->hs=!memcmp(h+9,"CDROM",5);
        if (d->hs || !memcmp(h+1,"CD001",5) || !memcmp(h+1,"BEA01",5) ||
            !memcmp(h+1,"NSR02",5) || !memcmp(h+1,"NSR03",5)) return 0;
    }
    return UNKNOWN;
}

static int iso_tree(Disc *d,byte *primary,byte *alternate) {
    byte h[256];
    d->block=le(primary+(d->hs?136:128),2);
    if (d->block!=2048 && d->block!=1024 && d->block!=512) return UNSUPPORTED;
    byte *root=primary+(d->hs?180:156);
    if (root[0]<34 || !(root[d->hs?24:25]&2)) return BAD;
    u64 start=(le(root+2,4)+root[1])*d->block;
    if (!disc_read(d,start,h,sizeof h)) return BAD;
    if (!d->hs) {
        for (unsigned i=34;i<=48;i++) {
            if (i+7<=h[0] && !memcmp(h+i,"SP\7\1\xbe\xef",6)) {
                d->rr=1;
                d->skip=h[i+6];
                break;
            }
        }
        if (!d->rr && alternate[0]) {
            d->joliet=alternate[6]==1;
            root=alternate+156;
            if (root[0]<34 || !(root[25]&2) || le(alternate+128,2)!=d->block) return BAD;
            start=(le(root+2,4)+root[1])*d->block;
        }
    }
    u64 size=le(root+10,4);
    if (!size || size<34 || !range_ok(d,start,size)) return BAD;
    if (d->a->probe && d->bytes>1048576) return 0;
    int err=iso_dir(d,L"",start,size,1);
    // Breadth-first traversal. Keep path and extent values independent of realloc.
    u64 budget=d->bytes;
    for (unsigned i=0;!err && i<d->count;i++) {
        DiscFile *f=&d->files[i];
        if (!f->dir) continue;
        Extent x=d->ext[f->first];
        if (x.size>budget || x.pos==start) return BAD;
        budget-=x.size;
        err=iso_dir(d,f->path,x.pos,x.size,f->depth+1);
    }
    return err;
}

static int disc_open(Archive *a) {
    Disc *d=a->disc=calloc(1,sizeof *d);
    if (!d) return MEMORY;
    d->a=a;
    int err=disc_layout(d);
    if (err) return err;
    byte p[2048],primary[2048]={0},alternate[2048]={0};
    int udf=0;
    u64 boot=0;
    for (unsigned i=16;i<144 && disc_read(d,2048ULL*i,p,2048);i++) {
        if (d->hs) {
            if (!memcmp(p+9,"CDROM",5) && p[8]==1) memcpy(primary,p,2048);
            break;
        }
        if (!memcmp(p+1,"NSR02",5) || !memcmp(p+1,"NSR03",5)) { udf=1; break; }
        if (!memcmp(p+1,"BEA01",5) || !memcmp(p+1,"BOOT2",5)) continue;
        if (memcmp(p+1,"CD001",5)) break;
        if (p[0]==1 && p[6]==1) memcpy(primary,p,2048);
        if (p[0]==2 && (p[6]==2 || (p[6]==1 && !memcmp(p+88,"%/",2) &&
            (p[90]=='@' || p[90]=='C' || p[90]=='E')))) memcpy(alternate,p,2048);
        if (!p[0] && !memcmp(p+7,"EL TORITO SPECIFICATION",23)) boot=le(p+71,4)*2048;
    }
    if (udf && d->bytes/2048<=UINT32_MAX) {
        d->input.read=udf_blocks;
        d->input.size=udf_size;
        d->udf=udfread_init();
        if (!d->udf) return MEMORY;
        if (!udfread_open_input(d->udf,&d->input)) {
            UDFDIR *root=udfread_opendir(d->udf,"/");
            if (!root) return BAD;
            err=a->probe && d->bytes>1048576?0:udf_tree(d,root,L"","",1);
            udfread_closedir(root);
            return err?err:boot_images(d,boot);
        }
        udfread_close(d->udf);
        d->udf=NULL;
    }
    if (!primary[0] && !d->hs) return udf?UNSUPPORTED:BAD;
    err=iso_tree(d,primary,alternate);
    return err?err:boot_images(d,boot);
}

static int disc_next(Archive *a) {
    Disc *d=a->disc;
    if (d->stream) {
        udfread_file_close(d->stream);
        d->stream=NULL;
    }
    if (a->cursor>=d->count) return END;
    DiscFile *f=&d->files[a->cursor++];
    a->size=f->dir?0:f->size;
    a->stamp=f->stamp;
    return 0;
}

static int zisofs_read(Disc *d,DiscFile *f,u64 pos,byte *dst,unsigned n) {
    Extent x=d->ext[f->first];
    byte head[16];
    if (x.size<16 || !disc_read(d,x.pos,head,16) ||
        memcmp(head,"\x37\xe4\x53\x96\xc9\xdb\xd6\x07",8) ||
        le(head+8,4)!=f->size || head[12]!=4 || head[13]!=f->zshift) return 0;
    unsigned block=1u<<f->zshift;
    while (n) {
        byte pair[8];
        u64 ix=16+4*(pos/block);
        if (ix+8>x.size || !disc_read(d,x.pos+ix,pair,8)) return 0;
        unsigned lo=le(pair,4),hi=le(pair+4,4);
        unsigned off=pos%block,take=block-off<n?block-off:n;
        if (hi<lo || hi>x.size || hi-lo>block+1024) return 0;
        if (hi==lo) memset(dst,0,take);
        else {
            byte *buf=malloc(block+hi-lo);
            if (!buf) return 0;
            uLongf len=block;
            int ok=disc_read(d,x.pos+lo,buf+block,hi-lo) &&
                uncompress(buf,&len,buf+block,hi-lo)==Z_OK && len>=off+take;
            if (ok) memcpy(dst,buf+off,take);
            free(buf);
            if (!ok) return 0;
        }
        pos+=take;
        dst+=take;
        n-=take;
    }
    return 1;
}

static int disc_data(Archive *a,u64 pos,byte *dst,unsigned n) {
    Disc *d=a->disc;
    DiscFile *f=&d->files[a->cursor-1];
    if (f->data) { memcpy(dst,f->data+(size_t)pos,n); return 1; }
    if (f->udf_path) {
        if (!d->stream) d->stream=udfread_file_open(d->udf,f->udf_path);
        return d->stream && udfread_file_read(d->stream,dst,n)==(ssize_t)n;
    }
    if (f->zshift) return zisofs_read(d,f,pos,dst,n);
    for (unsigned i=0;i<f->pieces && n;i++) {
        Extent x=d->ext[f->first+i];
        if (pos>=x.size) { pos-=x.size; continue; }
        unsigned take=x.size-pos<n?(unsigned)(x.size-pos):n;
        if (x.pos==UINT64_MAX) memset(dst,0,take);
        else if (!disc_read(d,x.pos+pos,dst,take)) return 0;
        pos=0;
        dst+=take;
        n-=take;
    }
    return !n;
}
