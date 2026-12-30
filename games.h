// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// Native readers use the documented layouts of the supported game archives.
static int obs_name(wchar_t *dst,unsigned cap,const byte *p,size_t n) {
    if (!n || n>=cap || memchr(p,0,n)) return 0;
    int k=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(const char*)p,(int)n,dst,cap-1);
    if (!k) k=MultiByteToWideChar(CP_ACP,0,(const char*)p,(int)n,dst,cap-1);
    dst[k]=0;
    return k>0;
}
static int game_file(Disc *d,const wchar_t *path,u64 off,u64 len) {
    return compressed_file(d,path,off,len,len,0,0,0);
}
static int game_index(Archive *a,int vp,int wad) {
    byte h[64];
    if (!read_at(a,0,h,16)) return BAD;
    unsigned width=vp?44:wad?32:64;
    u64 index=le(h+(vp||wad?8:4),4),count=le(h+(vp?12:wad?4:8),4);
    if (!vp && !wad) { if (count%64) return BAD; count/=64; }
    if (!count || count>500000 || (vp && le(h+4,4)>2) || index<12 ||
        index+count*width>a->length) return BAD;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    wchar_t parent[1024]={0};
    for (unsigned i=0;i<count;i++) {
        if (!read_at(a,index+i*width,h,width)) return BAD;
        byte *p=h+(vp?8:wad?16:0);
        wchar_t name[60],path[1024];
        if (!obs_name(name,60,p,strnlen((char*)p,vp?32:wad?16:56))) return BAD;
        u64 off=le(h+(vp||wad?0:56),4),size=le(h+(vp||wad?4:60),4);
        if (vp && !size && !wcscmp(name,L"..")) {
            if (!*parent) return BAD;
            wchar_t *q=wcsrchr(parent,L'\\');
            if (q) *q=0; else parent[0]=0;
            continue;
        }
        if (vp && !component_ok(name)) return BAD;
        if (wcslen(parent)+wcslen(name)+7>=1024) return BAD;
        swprintf(path,1024,L"%ls%ls%ls%ls",parent,*parent?L"\\":L"",name,wad?L".lmp":L"");
        if (vp && !size) {
            if (!tree_path(d,path,1)) return BAD;
            wcscpy(parent,path);
        } else if ((wad && h[13]) || game_file(d,path,off,size)) return BAD;
        if (a->probe) return 0;
    }
    return d->count?0:BAD;
}
static int game_string(const byte *buf,unsigned len,unsigned *pos,wchar_t *s,unsigned cap) {
    if (*pos>=len) return 0;
    const byte *start=buf+*pos,*end=memchr(start,0,len-*pos);
    if (!end) return 0;
    *pos=(unsigned)(end-buf)+1;
    s[0]=0;
    return start==end || obs_name(s,cap,start,(size_t)(end-start));
}
static int valve_tree(Disc *d,const byte *b,unsigned n,unsigned base,u64 limit) {
    unsigned p=0;
    wchar_t ext[256],folder[768],name[256],path[1024];
    for (;;) {
        if (!game_string(b,n,&p,ext,256)) return BAD;
        if (!*ext) return d->count?0:BAD;
        if (wcscmp(ext,L" ") && !component_ok(ext)) return BAD;
        for (;;) {
            if (!game_string(b,n,&p,folder,768)) return BAD;
            if (!*folder) break;
            if (!wcscmp(folder,L" ")) folder[0]=0;
            for (;;) {
                if (!game_string(b,n,&p,name,256)) return BAD;
                if (!*name) break;
                if (p+18>n || le(b+p+16,2)!=65535 || !component_ok(name) ||
                    wcslen(folder)+wcslen(name)+wcslen(ext)+3>=1024) return BAD;
                unsigned pre=le(b+p+4,2),vol=le(b+p+6,2);
                u64 off=le(b+p+8,4),len=le(b+p+12,4);
                int suffix=wcscmp(ext,L" ")!=0;
                swprintf(path,1024,L"%ls%ls%ls%ls%ls",folder,*folder?L"\\":L"",name,
                         suffix?L".":L"",suffix?ext:L"");
                DiscFile *f=tree_path(d,path,0);
                if (!f || p+18+pre>n) return BAD;
                f->verify=1; f->crc=le(b+p,4);
                p+=18;
                if (pre && add_piece(d,f,base+p,pre)) return BAD;
                p+=pre;
                if (len && vol!=0x7fff) {
                    if (vol>999) return BAD;
                    f->volume=vol+1; f->external=off; f->size+=len;
                } else if (len && (off+len>limit || add_piece(d,f,base+n+off,len))) return BAD;
                if (d->a->probe) return 0;
            }
        }
    }
}
static int valve_read(Archive *a,DiscFile *f,u64 pos,byte *dst,unsigned n) {
    Disc *d=a->disc;
    if (f->pieces) {
        Extent x=d->ext[f->first];
        if (pos<x.size) {
            unsigned k=x.size-pos<n?(unsigned)(x.size-pos):n;
            if (!read_at(a,x.pos+pos,dst,k)) return 0;
            pos+=k; n-=k; dst+=k;
        }
        pos-=x.size;
    }
    if (!n) return 1;
    if (!d->volume_file || d->volume_id!=f->volume) {
        size_t len=wcslen(a->path);
        if (len<8 || _wcsicmp(a->path+len-8,L"_dir.vpk")) return 0;
        wchar_t *path=_wcsdup(a->path);
        if (!path) return 0;
        swprintf(path+len-8,9,L"_%03u.vpk",f->volume-1);
        FILE *v=_wfsopen(path,L"rb",_SH_DENYWR);
        free(path);
        if (!v) return 0;
        if (d->volume_file) fclose(d->volume_file);
        d->volume_file=v; d->volume_id=f->volume;
    }
    return !_fseeki64(d->volume_file,f->external+pos,SEEK_SET) && fread(dst,1,n,d->volume_file)==n;
}
static int valve_open(Archive *a) {
    byte h[28];
    if (!read_at(a,0,h,12)) return BAD;
    unsigned ver=le(h+4,4),size=le(h+8,4),base=ver==1?12:28;
    if ((ver!=1 && ver!=2) || !size || size>64*1024*1024 || base+size>a->length ||
        !read_at(a,0,h,base)) return BAD;
    // The directory is copied into memory below. A forged VPK header can
    // advertise a 64 MiB table in an otherwise arbitrary file, so keep the
    // probe allocation bounded by the directory itself, while preserving
    // detection of large packages with a small directory.
    if (a->probe && size>4*1024*1024) return 0;
    u64 limit=ver==1?a->length-base-size:le(h+12,4);
    if (limit>a->length-base-size) return BAD;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    byte *data=malloc(size);
    if (!data) return MEMORY;
    int rc=read_at(a,base,data,size)?valve_tree(d,data,size,base,limit):BAD;
    free(data);
    return rc;
}
// Later HLLib layouts switched from 16 to 32-bit directory indices.
static int sga_wide(Archive *a,const byte *h,unsigned ver) {
    unsigned head=ver>=6?152:184;
    unsigned len=le(h+head-12,4),base=le(h+head-8,4);
    if (len<32 || len>67108864 || head+len>base || base>a->length) return BAD;
    if (a->probe && a->length>1024*1024) return 0;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    byte *t=malloc(len);
    if (!t) return MEMORY;
    int err=BAD;
    if (!read_at(a,head,t,len)) goto done;
    unsigned dirs=le(t+8,4),nd=le(t+12,4),files=le(t+16,4),nf=le(t+20,4);
    unsigned names=le(t+24,4),stride=ver==7?30:ver==6?26:22,seen=0;
    if (nd>500000 || nf>500000 || dirs>len || files>len || names>=len ||
        nd*20>len-dirs || nf*stride>len-files) goto done;
    for (unsigned i=0;i<nd;i++) {
        byte *r=t+dirs+i*20;
        unsigned p=le(r,4),first=le(r+12,4),end=le(r+16,4);
        wchar_t dir[768],name[256],path[1024];
        if (first>end || end>nf || !game_string(t+names,len-names,&p,dir,768)) goto done;
        for (unsigned j=first;j<end;j++) {
            byte *v=t+files+j*stride;
            p=le(v,4);
            if (++seen>nf || !game_string(t+names,len-names,&p,name,256) || !component_ok(name)) goto done;
            swprintf(path,1024,L"%ls%ls%ls",dir,*dir?L"\\":L"",name);
            u64 off=(u64)base+le(v+4,4),stored=le(v+8,4),size=le(v+12,4);
            if (compressed_file(d,path,off,stored,size,stored==size?0:15,0,0)) goto done;
            if (a->probe) { err=0; goto done; }
        }
    }
    if (seen && seen==nf) err=0;
done:
    free(t);
    return err;
}
static int relic_open(Archive *a,int big) {
    byte h[188];
    if (!read_at(a,0,h,180)) return BAD;
    unsigned ver=le(h+8,4),len=le(h+172,4),base=le(h+176,4);
    if (!big && (ver==6 || ver==7 || (ver==5 && le(h+176,4)==184+len))) return sga_wide(a,h,ver);
    if (!big && ver!=2 && ver!=4 && ver!=5) return UNSUPPORTED;
    unsigned at=180;
    if (!big && ver>=4) {
        if (!read_at(a,180,h,8) || le(h+(ver==5?4:0),4)!=1) return BAD;
        at=ver==5?le(h,4):184;
    }
    if (len<24 || len>67108864 || at<180 || (u64)at+len>base || base>a->length) return BAD;
    if (a->probe && a->length>1024*1024) return 0;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    byte *data=malloc(len);
    if (!data) return MEMORY;
    int err=BAD;
    if (!read_at(a,at,data,len)) goto done;
    unsigned dirs=le(data+6,4),nd=le(data+10,2),files=le(data+12,4),nf=le(data+16,2);
    unsigned names=le(data+18,4),stride=big?17:ver==2?20:22,seen=0;
    if (dirs>len || files>len || names>=len || nd*12>len-dirs || nf*stride>len-files) goto done;
    for (unsigned i=0;i<nd;i++) {
        byte *r=data+dirs+i*12;
        unsigned p=le(r,4),first=le(r+8,2),end=le(r+10,2);
        wchar_t dir[768],name[256],path[1024];
        if (first>end || end>nf || !game_string(data+names,len-names,&p,dir,768)) goto done;
        for (unsigned j=first;j<end;j++) {
            byte *v=data+files+j*stride;
            p=le(v,4);
            if (++seen>nf || !game_string(data+names,len-names,&p,name,256) || !component_ok(name)) goto done;
            swprintf(path,1024,L"%ls%ls%ls",dir,*dir?L"\\":L"",name);
            v+=big?5:ver==2?8:4;
            u64 off=(u64)base+le(v,4),stored=le(v+4,4),size=le(v+8,4);
            if (off<base+4ULL || !read_at(a,off-4,h,4) ||
                compressed_file(d,path,off,stored,size,stored==size?0:15,le(h,4),1)) goto done;
            if (a->probe) { err=0; goto done; }
        }
    }
    if (seen && seen==nf) err=0;
done:
    free(data);
    return err;
}
static int game_lumps(Archive *a,int source) {
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    byte h[16];
    for (unsigned i=0;i<(source?64:15);i++) {
        if (!read_at(a,source?8+16*i:4+8*i,h,8)) return BAD;
        unsigned off=le(h,4),len=le(h+4,4);
        if (!len) continue;
        wchar_t path[48];
        if (source && i==40) wcscpy(path,L"pakfile.zip");
        else swprintf(path,48,L"lump-%02u.bin",i);
        if (game_file(d,path,off,len)) return BAD;
    }
    return d->count?0:BAD;
}
static int xzp_open(Archive *a) {
    byte h[36];
    if (!read_at(a,0,h,36) || le(h+4,4)!=6 || le(h+20,4)!=36) return BAD;
    unsigned count=le(h+12,4),items=le(h+24,4),offset=le(h+28,4),size=le(h+32,4);
    if (!count || count>500000 || items>500000 || size>33554432 || items*12>size ||
        (u64)offset+size>a->length || !read_at(a,a->length-8,h,8) ||
        le(h,4)!=a->length || memcmp(h+4,"tFzX",4)) return BAD;
    if (a->probe && a->length>1024*1024) return 0;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    byte *names=malloc(size+1);
    unsigned *slots=calloc(2*items+1,sizeof(unsigned));
    int err=BAD;
    if (!names || !slots || !read_at(a,offset,names,size)) goto done;
    for (unsigned i=0;i<items;i++) {
        unsigned idx=le(names+12*i,4)%(2*items+1),k=0;
        while (slots[idx]) { if (++k>512) goto done; idx=(idx+1)%(2*items+1); }
        slots[idx]=i+1;
    }
    for (unsigned i=0;i<count;i++) {
        if (!read_at(a,36+12*i,h,12)) goto done;
        unsigned id=le(h,4),idx=id%(2*items+1);
        wchar_t path[1024];
        swprintf(path,1024,L"%08x.bin",id);
        for (unsigned k=0;k<=512 && slots[idx];k++,idx=(idx+1)%(2*items+1)) {
            byte *v=names+(slots[idx]-1)*12;
            if (le(v,4)!=id) continue;
            unsigned pos=le(v+4,4)-offset;
            if (!game_string(names,size,&pos,path,1024)) goto done;
            break;
        }
        if (game_file(d,path,le(h+8,4),le(h+4,4))) goto done;
    }
    err=0;
done:
    free(slots); free(names);
    return err;
}
static int gcf_open(Archive *a) {
    byte h[76];
    if (!read_at(a,0,h,76) || le(h,4)!=1 || le(h+4,4)!=1) return UNKNOWN;
    unsigned version=le(h+8,4),blocks=le(h+44,4);
    if ((version!=5 && version!=6) || !blocks || blocks>16000000) return BAD;
    u64 frag=76+28ULL*blocks;
    if (!read_at(a,frag,h,16) || le(h,4)!=blocks) return BAD;
    u64 dir=frag+16+4ULL*blocks;
    if (version==5) {
        if (!read_at(a,dir,h,20)) return BAD;
        dir+=20+8ULL*le(h,4);
    }
    if (!read_at(a,dir,h,56)) return BAD;
    unsigned count=le(h+12,4),bytes=le(h+24,4),names=le(h+28,4);
    if (!count || count>500000 || bytes>67108864 || 56+28*count+(u64)names>bytes) return BAD;
    u64 map=dir+bytes+8,check=map+4ULL*count;
    if (!read_at(a,check,h,8) || !read_at(a,check+8+le(h+4,4),h,24)) return BAD;
    unsigned size=le(h+8,4),start=le(h+12,4);
    if (!size || size>16777216) return BAD;
    if (a->probe && a->length>1024*1024) return 0;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    byte *data=malloc(bytes);
    int rc=BAD;
    if (!data || !read_at(a,dir,data,bytes)) goto done;
    for (unsigned i=1;i<count;i++) {
        byte *entry=data+56+i*28;
        unsigned flags=le(entry+12,4);
        if (!(flags&0x4000) || flags&256) continue;
        wchar_t path[1024]={0};
        unsigned id=i;
        for (unsigned depth=0;id;depth++) {
            if (id>=count || depth>=96) goto done;
            byte *v=data+56+id*28;
            unsigned p=le(v,4);
            wchar_t name[256];
            if (!game_string(data+56+28*count,names,&p,name,256) || !component_ok(name)) goto done;
            size_t len=wcslen(name),prior=wcslen(path);
            if (len+prior+2>1024) goto done;
            if (prior) {
                memmove(path+len+1,path,(prior+1)*sizeof *path);
                path[len]=L'\\';
            }
            memcpy(path,name,len*sizeof *path);
            id=le(v+16,4);
        }
        DiscFile *f=tree_path(d,path,0);
        if (!f || !read_at(a,map+4*i,h,4)) goto done;
        unsigned block=le(h,4),left=le(entry+4,4);
        while (left) {
            if (block>=blocks || !read_at(a,76+28ULL*block,h,28) || le(h+4,4)!=f->size) goto done;
            unsigned len=le(h+8,4),idx=le(h+12,4);
            block=le(h+16,4);
            if (!len || len>left) goto done;
            left-=len;
            while (len) {
                unsigned n=len<size?len:size;
                if (idx>=blocks || add_piece(d,f,start+(u64)idx*size,n)) goto done;
                len-=n;
                if (len) {
                    if (!read_at(a,frag+16+4ULL*idx,h,4)) goto done;
                    idx=le(h,4);
                }
            }
        }
        if (a->probe) break;
    }
    if (d->count) rc=0;
done:
    free(data);
    return rc;
}
// Microsoft MSF 7.00 stream directory. Preserve stream IDs, including unnamed streams.
static int pdb_open(Archive *a) {
    byte h[56];
    if (!read_at(a,0,h,56) || memcmp(h,"Microsoft C/C++ MSF 7.00\r\n\x1a" "DS\0\0\0",32)) return UNKNOWN;
    unsigned bs=le(h+32,4),pages=le(h+40,4),bytes=le(h+44,4);
    u64 map=le(h+52,4)*(u64)bs;
    if (bs<512 || bs>65536 || (bs&(bs-1)) || (u64)pages*bs>a->length ||
        bytes<4 || bytes>67108864 || ((bytes+bs-1)/bs)>bs/4) return BAD;
    if (a->probe && a->length>1024*1024) return 0;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    byte *data=malloc(bytes);
    if (!data) return MEMORY;
    int err=BAD;
    for (unsigned i=0;i<bytes;i+=bs) {
        if (!read_at(a,map+4*(i/bs),h,4) || le(h,4)>=pages ||
            !read_at(a,le(h,4)*(u64)bs,data+i,bytes-i<bs?bytes-i:bs)) goto done;
    }
    unsigned count=le(data,4);
    if (!count || count>500000 || count>(bytes-4)/4) goto done;
    unsigned p=4+count*4;
    for (unsigned i=0;i<count;i++) {
        unsigned left=le(data+4+i*4,4);
        if (left==UINT_MAX) continue;
        wchar_t name[64];
        swprintf(name,64,L"Streams\\%05u.bin",i);
        DiscFile *f=tree_path(d,name,0);
        if (!f) goto done;
        while (left) {
            unsigned n=left>bs?bs:left;
            if (p>bytes-4 || le(data+p,4)>=pages || add_piece(d,f,le(data+p,4)*(u64)bs,n)) goto done;
            p+=4; left-=n;
        }
    }
    if (d->count) err=0;
done:
    free(data);
    return err;
}
// Plain CAT indexes. Resolve only the adjacent DAT with the same base name.
static int cat_open(Archive *a) {
    if (!a->length || a->length>33554432) return UNKNOWN;
    if (a->probe && a->length>1024*1024) return 0;
    byte *data=calloc((size_t)a->length+1,1);
    wchar_t *path=_wcsdup(a->path);
    int rc=UNKNOWN;
    FILE *volume=NULL;
    if (!data || !path || !read_at(a,0,data,(size_t)a->length) || memchr(data,0,(size_t)a->length)) goto done;
    wcscpy(path+wcslen(path)-4,L".dat");
    volume=_wfsopen(path,L"rb",_SH_DENYWR);
    if (!volume || _fseeki64(volume,0,SEEK_END)) goto done;
    int64_t end=_ftelli64(volume);
    if (end<0) goto done;
    Disc *d=new_tree(a);
    if (!d) { rc=MEMORY; goto done; }
    d->bytes=(u64)end;
    u64 offset=0;
    for (char *p=(char*)data;*p;) {
        char *next=strchr(p,'\n');
        if (next) *next++=0;
        size_t n=strlen(p);
        if (n && p[n-1]=='\r') p[n-1]=0;
        char *last=strrchr(p,' ');
        if (!last) goto done;
        if (strlen(last+1)==32 && strspn(last+1,"0123456789abcdefABCDEF")==32) {
            *last=0;
            last=strrchr(p,' ');
            if (!last || !last[1] || strspn(last+1,"0123456789")!=strlen(last+1)) goto done;
            *last=0;
            last=strrchr(p,' ');
        }
        if (!last || !last[1] || strspn(last+1,"0123456789")!=strlen(last+1)) goto done;
        u64 size=_strtoui64(last+1,NULL,10);
        wchar_t name[1024];
        if (!obs_name(name,1024,(byte*)p,(size_t)(last-p)) || game_file(d,name,offset,size)) goto done;
        offset+=size;
        if (!next) break;
        p=next;
    }
    if (offset!=d->bytes || !d->count) goto done;
    fclose(a->file);
    a->file=volume; volume=NULL; a->length=d->bytes;
    memset(a->windows,0,sizeof a->windows);
    rc=0;
done:
    if (volume) fclose(volume);
    free(path); free(data);
    return rc;
}
