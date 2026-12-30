// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// UDIF logical sectors are 512 bytes, independent of HFS allocation blocks.
typedef struct { u64 start,end,offset,length; unsigned kind,partition; } DmgRun;
struct Dmg { DmgRun *runs; unsigned count,cap,cache; byte *data; };
static void dmg_free(Dmg *m) {
    if (m) { free(m->runs); free(m->data); free(m); }
}
static unsigned mac16(const byte *p) { return p[0]*256u+p[1]; }
static u64 mac64(const byte *p) { return ((u64)be(p)<<32)|be(p+4); }
static int dmg_compare(const void *x,const void *y) {
    const DmgRun *a=x,*b=y;
    return a->start<b->start?-1:a->start>b->start;
}
static int dmg_table(Disc *d,byte *p,size_t n,u64 fork,u64 length) {
    Dmg *m=d->dmg;
    if (n<204 || memcmp(p,"mish",4) || be(p+4)!=1) return 0;
    u64 first=mac64(p+8),total=mac64(p+16),base=mac64(p+24);
    unsigned count=be(p+200);
    if (count>(n-204)/40 || first>d->bytes/512 || total>d->bytes/512-first || base>length) return 0;
    p+=204;
    for (unsigned i=0;i<count;i++,p+=40) {
        unsigned kind=be(p);
        if (kind==UINT_MAX) break;
        if (kind==0x7ffffffe) continue;
        u64 at=mac64(p+8),blocks=mac64(p+16),off=mac64(p+24),len=mac64(p+32);
        if (!blocks) continue;
        if (at>total || blocks>total-at) return 0;
        if (!kind || kind==2) off=len=0;
        else if (off>length-base || len>length-base-off || !len) return 0;
        else if (kind==1) { if (len!=blocks*512) return 0; }
        else if ((kind!=0x80000005 && kind!=0x80000006) || blocks>131072 || len>67108864) return 0;
        if (m->count==m->cap) {
            if (m->cap>=524288) return 0;
            unsigned cap=m->cap?2*m->cap:128;
            DmgRun *v=realloc(m->runs,cap*sizeof *v);
            if (!v) return 0;
            m->runs=v; m->cap=cap;
        }
        m->runs[m->count++]=(DmgRun){(first+at)*512,(first+at+blocks)*512,fork+base+off,len,kind,!at};
    }
    return 1;
}
static int dmg_read(Disc *d,u64 pos,byte *dst,size_t n) {
    Dmg *m=d->dmg;
    while (n) {
        unsigned lo=0,hi=m->count;
        while (lo<hi) {
            unsigned k=(lo+hi)/2;
            if (m->runs[k].end<=pos) lo=k+1; else hi=k;
        }
        if (lo==m->count || m->runs[lo].start>pos) return 0;
        DmgRun r=m->runs[lo];
        size_t take=r.end-pos<n?(size_t)(r.end-pos):n;
        if (r.kind==1) {
            if (!read_at(d->a,r.offset+pos-r.start,dst,take)) return 0;
        } else if (r.kind<=2) memset(dst,0,take);
        else {
            if (m->cache!=lo+1) {
                unsigned size=(unsigned)(r.end-r.start);
                m->cache=0;
                free(m->data);
                m->data=malloc(size);
                byte *src=malloc((size_t)r.length);
                int ok=m->data && src && read_at(d->a,r.offset,src,(size_t)r.length);
                if (ok && r.kind==0x80000005) {
                    uLongf out=size;
                    ok=uncompress(m->data,&out,src,(uLong)r.length)==Z_OK && out==size;
                } else if (ok) {
                    unsigned out=size;
                    ok=BZ2_bzBuffToBuffDecompress((char*)m->data,&out,(char*)src,(unsigned)r.length,0,0)==BZ_OK && out==size;
                }
                free(src);
                if (!ok) return 0;
                m->cache=lo+1;
            }
            memcpy(dst,m->data+(size_t)(pos-r.start),take);
        }
        dst+=take; pos+=take; n-=take;
    }
    return 1;
}

typedef struct {
    unsigned parent,id,dir,depth;
    wchar_t *name;
    byte fork[80];
} MacEntry;
static int mac_fork(Disc *d,u64 base,unsigned block,const byte *fork,u64 pos,byte *dst,u64 n,DiscFile *file) {
    if (pos>mac64(fork) || n>mac64(fork)-pos) return 0;
    for (unsigned i=0;i<8 && n;i++) {
        u64 at=(u64)be(fork+16+8*i)*block,len=(u64)be(fork+20+8*i)*block;
        if (pos>=len) { pos-=len; continue; }
        u64 take=n<len-pos?n:len-pos;
        if (!range_ok(d,base,at+len)) return 0;
        if (file) {
            if (add_piece(d,file,base+at+pos,take)) return 0;
        } else {
            if (!disc_read(d,base+at+pos,dst,(size_t)take)) return 0;
            dst+=(size_t)take;
        }
        n-=take; pos=0;
    }
    return !n;
}
// Catalog leaf keys are sorted by parent CNID, not by path.
static int mac_tree(Disc *d,u64 base,unsigned block,MacEntry *items,unsigned count,
                    unsigned parent,const wchar_t *path,unsigned depth) {
    if (depth>96) return 0;
    unsigned lo=0,hi=count;
    while (lo<hi) {
        unsigned k=(lo+hi)/2;
        if (items[k].parent<parent) lo=k+1; else hi=k;
    }
    for (;lo<count && items[lo].parent==parent;lo++) {
        MacEntry *e=items+lo;
        if (e->depth) return 0;
        e->depth=depth;
        DiscFile *f=add_file(d,path,e->name,e->dir,depth);
        if (!f) return 0;
        if (e->dir) {
            if (!mac_tree(d,base,block,items,count,e->id,f->path,depth+1)) return 0;
        } else if (!mac_fork(d,base,block,e->fork,0,NULL,mac64(e->fork),f)) return 0;
    }
    return 1;
}
static int mac_volume(Disc *d,u64 base,const byte *vh) {
    unsigned block=be(vh+40);
    const byte *cat=vh+272;
    byte header[64];
    if (block<512 || block>1<<24 || (block&(block-1)) ||
        !mac_fork(d,base,block,cat,0,header,sizeof header,NULL) || header[8]!=1) return 0;
    unsigned size=mac16(header+32),leaf=be(header+24),count=0,cap=0;
    if (size<512 || (size&(size-1))) return 0;
    byte *node=malloc(size);
    MacEntry *items=NULL;
    int ok=0;
    unsigned prev=0,names=0;
    if (!node) return 0;
    for (unsigned step=0;leaf;step++) {
        if (step>=268435456u/size ||
            !mac_fork(d,base,block,cat,(u64)leaf*size,node,size,NULL) ||
            node[8]!=255 || be(node+4)!=prev) goto done;
        prev=leaf; leaf=be(node);
        unsigned num=mac16(node+10);
        if (!num || num>size/4) goto done;
        for (unsigned i=0;i<num;i++) {
            unsigned off=mac16(node+size-2*i-2),end=mac16(node+size-2*i-4);
            if (off<14 || off+10>end || end>size-2*(num+1)) goto done;
            byte *key=node+off;
            unsigned keylen=2+mac16(key),chars=mac16(key+6),parent=be(key+2);
            if (chars>255 || keylen!=8+2*chars || off+keylen+2>end) goto done;
            byte *rec=key+keylen;
            unsigned type=mac16(rec);
            if (type==3 || type==4 || parent==1) continue;
            if ((type!=1 && type!=2) || off+keylen+(type==1?88:248)>end || !chars ||
                (count && items[count-1].parent>parent) || (names+=chars)>16000000) goto done;
            if (count==cap) {
                if (cap>=524288) goto done;
                cap=cap?cap*2:128;
                MacEntry *v=realloc(items,cap*sizeof *items);
                if (!v) goto done;
                items=v;
            }
            MacEntry *e=&items[count++];
            *e=(MacEntry){.parent=parent,.dir=type==1,.id=be(rec+8)};
            wchar_t name[257];
            for (unsigned j=0;j<chars;j++) {
                wchar_t c=(wchar_t)mac16(key+8+j*2);
                name[j]=(c<32 || wcschr(L"\\/:*?\"<>|",c))?L'_':c;
            }
            name[chars]=0;
            if (name[chars-1]==L'.' || name[chars-1]==L' ') name[chars-1]=L'_';
            if (!component_ok(name)) name[0]=L'_';
            if (!component_ok(name) || !(e->name=_wcsdup(name))) goto done;
            if (type==2) {
                if (rec[41]&0x20) goto done; // UF_COMPRESSED needs the attributes tree
                memcpy(e->fork,rec+88,80);
            }
        }
    }
    ok=count && mac_tree(d,base,block,items,count,2,L"",1) && count==d->count;
done:
    for (unsigned i=0;i<count;i++) free(items[i].name);
    free(items); free(node);
    return ok;
}

static int dmg_open(Archive *a) {
    byte h[512];
    if (a->length<512 || !read_at(a,a->length-512,h,512) || memcmp(h,"koly",4)) return UNKNOWN;
    u64 xml=mac64(h+216),len=mac64(h+224),sectors=mac64(h+492);
    u64 fork=mac64(h+24),length=mac64(h+32);
    if (be(h+4)!=4 || be(h+8)!=512 || be(h+60)>1 || !sectors || sectors>(1ULL<<44) ||
        !len || len>33554432 || xml>a->length-512 || len>a->length-512-xml ||
        fork>xml || length>xml-fork) return BAD;
    // A type probe only needs the validated UDIF trailer. Do not decode a
    // potentially 32 MiB plist while Total Commander is testing a file.
    if (a->probe && a->length>1024*1024) return 0;
    Disc *d=a->disc=calloc(1,sizeof *d);
    if (!d || !(d->dmg=calloc(1,sizeof(Dmg)))) return MEMORY;
    d->a=a; d->bytes=sectors*512;
    Dmg *m=d->dmg;
    char *buf=calloc((size_t)len+1,1);
    if (!buf) return MEMORY;
    int err=BAD;
    if (!read_at(a,xml,buf,(size_t)len)) goto done;
    char *p=strstr(buf,"<key>blkx</key>");
    if (!p) goto done;
    char *stop=strstr(p,"</array>");
    if (!stop) goto done;
    *stop=0;
    while ((p=strstr(p,"<data>"))) {
        p+=6;
        char *end=strstr(p,"</data>");
        if (!end) goto done;
        size_t n=decode_mail((byte*)p,(size_t)(end-p),"base64");
        if (n==SIZE_MAX || !dmg_table(d,(byte*)p,n,fork,length)) goto done;
        p=end+7;
    }
    if (!m->count) goto done;
    qsort(m->runs,m->count,sizeof *m->runs,dmg_compare);
    u64 next=0;
    for (unsigned i=0;i<m->count;i++) {
        if (m->runs[i].start!=next) goto done;
        next=m->runs[i].end;
    }
    if (next!=d->bytes) goto done;
    if (a->probe) { err=0; goto done; }
    // A partition usually has its own blkx. Probe its volume header only.
    for (unsigned i=0,tries=0;i<m->count && tries<32;i++) {
        u64 base=m->runs[i].start;
        if (base && !m->runs[i].partition) continue;
        tries++;
        if (base+1536>d->bytes) continue;
        if (!disc_read(d,base+1024,h,512)) goto done;
        if (memcmp(h,"H+\0\4",4) && memcmp(h,"HX\0\5",4)) continue;
        if (mac_volume(d,base,h)) { err=0; goto done; }
        if (d->count) goto done;
    }
    err=add_piece(d,add_file(d,L"",L"disk.img",0,1),0,d->bytes);
done:
    free(buf);
    return err;
}
