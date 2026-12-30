// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// Share the WCX directory index and extraction path across all readers.
static Disc *new_tree(Archive *a) {
    Disc *d=a->disc=calloc(1,sizeof *d);
    if (d) { d->a=a; d->sector=2048; d->bytes=a->length; }
    return d;
}

static int extension(Archive *a,const wchar_t *s) {
    const wchar_t *p=wcsrchr(a->path,L'.');
    return p && !_wcsicmp(p,s);
}

static DiscFile *tree_path(Disc *d,const wchar_t *name,int dir) {
    wchar_t path[1024],current[1024]={0};
    if (!name || !*name || wcslen(name)>=1024 || wcschr(name,L':')) return NULL;
    wcscpy(path,name);
    for (wchar_t *p=path;*p;p++) if (*p==L'/') *p=L'\\';
    if (!dir && d->recent_parent) {
        wchar_t *leaf=wcsrchr(path,L'\\');
        if (leaf && leaf!=path && leaf[1]) {
            *leaf=0;
            if (!wcscmp(path,d->recent_parent) && component_ok(leaf+1))
                return add_file(d,d->recent_parent,leaf+1,0,d->recent_depth+1);
            *leaf=L'\\';
        }
    }
    unsigned depth=0;
    for (wchar_t *s=path;*s;) {
        wchar_t *end=wcschr(s,L'\\');
        if (end) *end=0;
        if (!component_ok(s)) return NULL;
        s=end?end+1:s+wcslen(s);
    }
    const wchar_t *parent=L"";
    for (wchar_t *s=path;*s;) {
        size_t len=wcslen(s);
        wchar_t *next=s+len+1;
        int last=(size_t)(s-path)+len>=wcslen(name)-1;
        if (++depth>96) return NULL;
        if (*current) wcscat(current,L"\\");
        wcscat(current,s);
        if (last && !dir) {
            d->recent_parent=parent;
            d->recent_depth=depth-1;
            return add_file(d,parent,s,0,depth);
        }
        unsigned idx=d->capacity?d->slots[path_slot(d,current,2*d->capacity-1)]:0;
        DiscFile *f=idx?&d->files[idx-1]:NULL;
        if (!f) f=add_file(d,parent,s,1,depth);
        if (!f || !f->dir) return NULL;
        if (last) return f;
        parent=f->path;
        s=next;
    }
    return NULL;
}

static DiscFile *memory_file(Disc *d,const wchar_t *path,const void *data,size_t size) {
    if (d->memory+size>256ULL*1024*1024) return NULL;
    DiscFile *f=tree_path(d,path,0);
    if (!f) return NULL;
    f->data=malloc(size?size:1);
    if (!f->data) return NULL;
    if (size) memcpy(f->data,data,size);
    f->size=size;
    d->memory+=size;
    return f;
}

static int compressed_file(Disc *d,const wchar_t *path,u64 pos,u64 packed,u64 size,unsigned codec,unsigned crc,int check) {
    DiscFile *f=tree_path(d,path,0);
    if (!f || add_piece(d,f,pos,packed)) return BAD;
    f->stored=packed;
    f->size=size;
    f->codec=codec;
    f->crc=crc;
    f->verify=check;
    return 0;
}

static int unpack_stream(Archive *a,HANDLE out,DiscFile *f) {
    byte src[32768],dst[32768];
    z_stream z={0};
    if (inflateInit2(&z,f->codec==8?-15:15)!=Z_OK) return MEMORY;
    u64 remain=f->stored,pos=a->disc->ext[f->first].pos,total=0;
    unsigned crc=0;
    int err=BAD;
    for (;;) {
        if (!z.avail_in && remain) {
            unsigned n=remain>sizeof src?sizeof src:(unsigned)remain;
            if (!read_at(a,pos,src,n)) break;
            pos+=n; remain-=n; z.next_in=src; z.avail_in=n;
        }
        z.next_out=dst; z.avail_out=sizeof dst;
        int rc=inflate(&z,Z_NO_FLUSH);
        unsigned n=sizeof dst-z.avail_out;
        if (total+n>f->size) break;
        total+=n;
        crc=crc32(crc,dst,n);
        DWORD done;
        if (n && out && (!WriteFile(out,dst,n,&done,NULL) || done!=n)) { err=WRITE_ERR; break; }
        if (n && a->progress && !a->progress(NULL,n)) { err=CANCEL; break; }
        if (rc==Z_STREAM_END) {
            if (total==f->size && (!f->verify || crc==f->crc)) err=0;
            break;
        }
        if (rc!=Z_OK) break;
    }
    inflateEnd(&z);
    return err;
}

// ZIP central directory, including data descriptors and ZIP64 overrides.
static int msix(Archive *a) {
    byte tail[65557],h[64];
    size_t n=a->length>sizeof tail?sizeof tail:(size_t)a->length;
    if (n<22 || !read_at(a,a->length-n,tail,n)) return BAD;
    size_t i=n-22;
    while (memcmp(tail+i,"PK\5\6",4) || i+22+le(tail+i+20,2)!=n) {
        if (!i) return BAD;
        --i;
    }
    const byte *e=tail+i;
    if (le(e+4,4)) return UNSUPPORTED;
    u64 count=le(e+10,2),start=le(e+16,4),bytes=le(e+12,4),stop=a->length-n+i;
    if (count==65535 || start==UINT32_MAX || bytes==UINT32_MAX) {
        if (stop<20 || !read_at(a,stop-20,h,20) || memcmp(h,"PK\6\7",4)) return BAD;
        stop=le(h+8,8);
        if (!read_at(a,stop,h,56) || memcmp(h,"PK\6\6",4) || le(h+16,8)) return BAD;
        count=le(h+32,8); start=le(h+48,8); bytes=le(h+40,8);
    }
    if (start>stop || bytes>stop-start || count>500000) return BAD;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    u64 p=start;
    int manifest=0;
    unsigned probe_entries=0;
    for (u64 k=0;k<count;k++) {
        if (!read_at(a,p,h,46) || memcmp(h,"PK\1\2",4)) return BAD;
        unsigned flags=le(h+8,2),codec=le(h+10,2),crc=le(h+16,4);
        unsigned len=le(h+28,2),extra=le(h+30,2),comment=le(h+32,2);
        u64 size=le(h+24,4),packed=le(h+20,4),local=le(h+42,4);
        if ((flags&1) || (codec!=0 && codec!=8)) return UNSUPPORTED;
        char raw[4096];
        wchar_t name[1024];
        if (!len || len>=sizeof raw || !read_at(a,p+46,raw,len) || memchr(raw,0,len)) return BAD;
        raw[len]=0;
        if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw,-1,name,1024)) return BAD;
        if (a->probe && a->length>1048576) {
            // MSIX manifests are conventionally near the start of the
            // central directory. Avoid walking hundreds of thousands of
            // arbitrary ZIP entries during repeated type probes.
            if (++probe_entries>8192) return UNKNOWN;
            p+=46+len+extra+comment;
            if (p>start+bytes) return BAD;
            if (size && (!_wcsicmp(name,L"AppxManifest.xml") ||
                !_wcsicmp(name,L"AppxMetadata/AppxBundleManifest.xml") ||
                !_wcsicmp(name,L"AppxMetadata\\AppxBundleManifest.xml"))) return 0;
            continue;
        }
        for (u64 q=p+46+len,end=q+extra;q+4<=end;) {
            if (!read_at(a,q,h,4)) return BAD;
            unsigned type=le(h,2),l=le(h+2,2);
            q+=4;
            if (l>end-q) return BAD;
            if (type==1) {
                u64 *fields[]={&size,&packed,&local};
                for (unsigned j=0;j<3;j++) if (*fields[j]==UINT32_MAX) {
                    if (l<8 || !read_at(a,q,h,8)) return BAD;
                    *fields[j]=le(h,8); q+=8; l-=8;
                }
            }
            q+=l;
        }
        p+=46+len+extra+comment;
        if (p>start+bytes || !read_at(a,local,h,30) || memcmp(h,"PK\3\4",4) ||
            le(h+8,2)!=codec || (h[6]&1)) return BAD;
        u64 data=local+30+le(h+26,2)+le(h+28,2);
        if (data>start || packed>start-data || (!codec && size!=packed)) return BAD;
        if (raw[len-1]=='/') {
            if (!tree_path(d,name,1)) return BAD;
        } else {
            if (!_wcsicmp(name,L"AppxManifest.xml") ||
                !_wcsicmp(name,L"AppxMetadata/AppxBundleManifest.xml") ||
                !_wcsicmp(name,L"AppxMetadata\\AppxBundleManifest.xml")) manifest=size!=0;
            int err=compressed_file(d,name,data,packed,size,codec,crc,1);
            if (err) return err;
        }
    }
    return manifest?0:UNKNOWN;
}
