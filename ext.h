// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// Read-only ext3/ext4. Never mount or replay a journal.
typedef struct {
    Disc *d;
    u64 base,blocks,gdt;
    unsigned bs,ipg,isize,desc,inodes,steps;
    uint32_t ancestors[97];
} ExtFs;

static int ext_bytes(ExtFs *fs,u64 block,void *buf,unsigned n) {
    return block<fs->blocks && n<=fs->bs && read_at(fs->d->a,fs->base+block*fs->bs,buf,n);
}

static int ext_run(ExtFs *fs,DiscFile *f,u64 max,u64 block,u64 bytes) {
    if (f->size>=max || !bytes) return 0;
    if (bytes>max-f->size) bytes=max-f->size;
    if (block && (block>=fs->blocks || bytes>(fs->blocks-block)*fs->bs)) return BAD;
    u64 pos=block?fs->base+block*fs->bs:UINT64_MAX;
    if (f->pieces) {
        Extent *last=&fs->d->ext[fs->d->segments-1];
        if ((block && last->pos!=UINT64_MAX && last->pos+last->size==pos) ||
            (!block && last->pos==UINT64_MAX)) {
            last->size+=bytes; f->size+=bytes;
            return 0;
        }
    }
    return add_piece(fs->d,f,pos,bytes);
}

static int ext_indirect(ExtFs *fs,DiscFile *f,u64 max,uint32_t block,unsigned depth) {
    if (!depth || !block) {
        u64 len=fs->bs;
        for (unsigned j=0;j<depth;j++) len*=fs->bs/4;
        return ext_run(fs,f,max,block,len);
    }
    if (++fs->steps>1000000) return BAD;
    byte *data=malloc(fs->bs);
    if (!data) return MEMORY;
    int err=ext_bytes(fs,block,data,fs->bs)?0:BAD;
    for (unsigned i=0;!err && i<fs->bs && f->size<max;i+=4)
        err=ext_indirect(fs,f,max,le(data+i,4),depth-1);
    free(data);
    return err;
}

static int ext_map(ExtFs *fs,DiscFile *f,u64 max,const byte *node,unsigned n,unsigned depth) {
    if (depth>5 || le(node,2)!=0xf30a || le(node+6,2)!=depth ||
        ++fs->steps>1000000) return BAD;
    unsigned count=le(node+2,2);
    if (count>(n-12)/12 || count>le(node+4,2)) return BAD;
    for (unsigned j=0;j<count && f->size<max;j++) {
        const byte *r=node+12+12*j;
        int err;
        if (depth) {
            u64 block=le(r+4,4)+(le(r+8,2)<<32);
            byte *buf=malloc(fs->bs);
            if (!buf) return MEMORY;
            err=ext_bytes(fs,block,buf,fs->bs)?ext_map(fs,f,max,buf,fs->bs,depth-1):BAD;
            free(buf);
        } else {
            u64 at=le(r,4)*fs->bs,blocks=le(r+4,2),block=le(r+8,4)+(le(r+6,2)<<32);
            if (at<f->size || !blocks) return BAD;
            if (blocks>32768) { blocks-=32768; block=0; }
            err=ext_run(fs,f,max,0,at-f->size);
            if (!err) err=ext_run(fs,f,max,block,blocks*fs->bs);
        }
        if (err) return err;
    }
    return 0;
}

static int ext_inode(ExtFs *fs,unsigned ino,const wchar_t *parent,const wchar_t *name,unsigned depth) {
    if (!ino || ino>fs->inodes || depth>96 || ++fs->steps>1000000) return BAD;
    byte g[64],in[128];
    u64 off=fs->gdt+(u64)((ino-1)/fs->ipg)*fs->desc;
    if (off+fs->desc>fs->base+fs->blocks*fs->bs || !read_at(fs->d->a,off,g,fs->desc)) return BAD;
    u64 table=le(g+8,4)+(fs->desc==64?(le(g+40,4)<<32):0);
    if (table>=fs->blocks) return BAD;
    off=table*fs->bs+(u64)((ino-1)%fs->ipg)*fs->isize;
    if (off+128>fs->blocks*fs->bs || !read_at(fs->d->a,fs->base+off,in,128)) return BAD;
    unsigned type=in[1]>>4,flags=le(in+32,4);
    if (!depth && type!=4) return BAD;
    if (type!=4 && type!=8) return 0;
    if (flags&(0x800|0x10000000|4)) return UNSUPPORTED;
    u64 size=le(in+4,4)+(le(in+108,4)<<32);
    if (size>(1ULL<<48)) return BAD;
    Disc *d=fs->d;
    DiscFile root={.path=(wchar_t*)parent,.first=d->segments};
    DiscFile *f=depth?add_file(d,parent,name,type==4,depth):&root;
    if (!f) return BAD;
    f->stamp=le(in+16,4);
    int err=0;
    if (flags&0x80000) {
        err=ext_map(fs,f,size,in+40,60,le(in+46,2));
        if (!err) err=ext_run(fs,f,size,0,size-f->size);
    } else {
        for (unsigned j=0;j<15 && f->size<size && !err;j++)
            err=ext_indirect(fs,f,size,le(in+40+j*4,4),j<12?0:j-11);
    }
    if (err || f->size!=size) return err?err:BAD;
    if (type!=4) return 0;
    if (size>128*1024*1024) return BAD;
    for (unsigned i=0;i<depth;i++) if (fs->ancestors[i]==ino) return BAD;
    fs->ancestors[depth]=ino;
    const wchar_t *path=f->path;
    unsigned first=f->first,pieces=f->pieces;
    byte *buf=malloc(fs->bs);
    if (!buf) return MEMORY;
    for (unsigned i=0;!err && i<pieces;i++) {
        Extent x=d->ext[first+i];
        if (x.pos==UINT64_MAX) continue;
        for (u64 k=0;!err && k<x.size;k+=fs->bs) {
            if (x.size-k<fs->bs || !read_at(d->a,x.pos+k,buf,fs->bs)) { err=BAD; break; }
            for (unsigned p=0;!err && p<fs->bs;) {
                if (fs->bs-p<8) { err=BAD; break; }
                unsigned child=le(buf+p,4),rec=le(buf+p+4,2),len=buf[p+6];
                if (fs->bs==65536 && (!rec || rec==65535)) rec=65536;
                if (rec<8+len || rec%4 || rec>fs->bs-p) { err=BAD; break; }
                if (child && len && !memchr(buf+p+8,0,len)) {
                    wchar_t part[256];
                    int chars=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(char*)buf+p+8,len,part,255);
                    part[chars]=0;
                    if (component_ok(part)) err=ext_inode(fs,child,path,part,depth+1);
                }
                p+=rec;
            }
        }
    }
    free(buf);
    return err;
}

static int ext_index(Archive *a,u64 base,u64 length,const wchar_t *prefix) {
    byte sb[1024];
    if (base>a->length || length>a->length-base || length<2048 || !read_at(a,base+1024,sb,1024) || le(sb+56,2)!=0xef53) return UNKNOWN;
    unsigned log=le(sb+24,4),flags=le(sb+96,4);
    if (log>6 || (flags&(0x10|0x8|0x10000|0x20000))) return UNSUPPORTED;
    ExtFs fs={.base=base,.bs=1024u<<log,.inodes=le(sb,4),.ipg=le(sb+40,4),
        .isize=le(sb+76,4)?le(sb+88,2):128,.desc=(flags&128)?(unsigned)le(sb+254,2):32};
    fs.blocks=le(sb+4,4)+((flags&128)?le(sb+336,4)<<32:0);
    if ((fs.desc!=32 && fs.desc!=64) || !fs.ipg || fs.isize<128 || fs.isize>fs.bs ||
        fs.blocks>length/fs.bs) return BAD;
    if (a->probe && length>1048576 && !a->disc) return 0;
    fs.gdt=base+(fs.bs==1024?2048:fs.bs);
    fs.d=a->disc?a->disc:new_tree(a);
    return fs.d?ext_inode(&fs,2,prefix,L"",0):MEMORY;
}

static int ext_open(Archive *a,u64 base) {
    return base>a->length?UNKNOWN:ext_index(a,base,a->length-base,L"");
}

static int image_fs(Archive *a) {
    int err=ext_open(a,0);
    if (err!=UNKNOWN) return err;
    byte h[512],entry[128];
    if (!read_at(a,0,h,512) || le(h+510,2)!=0xaa55) return UNKNOWN;
    for (unsigned i=446;i<510;i+=16) if (h[i+4]==0x83) {
        err=ext_open(a,le(h+i+8,4)*512);
        if (err!=UNKNOWN) return err;
    }
    if (!read_at(a,512,h,512) || memcmp(h,"EFI PART",8)) return UNKNOWN;
    u64 table=le(h+72,8),stride=le(h+84,4);
    if (table>a->length/512 || stride<128 || stride>4096) return BAD;
    for (unsigned i=0;i<le(h+80,4) && i<1024;i++) {
        if (!read_at(a,table*512+i*stride,entry,128)) return BAD;
        u64 lba=le(entry+32,8);
        if (lba && lba<=a->length/512) {
            err=ext_open(a,lba*512);
            if (err!=UNKNOWN) return err;
        }
    }
    return UNKNOWN;
}
