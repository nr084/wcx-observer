// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// ASCII CPIO. Offsets in an RPM are aligned relative to its payload.
typedef struct { u64 dev,ino; unsigned index; } CpioLink;

static int link_order(const void *x,const void *y) {
    const CpioLink *a=x,*b=y;
    if (a->dev!=b->dev) return a->dev<b->dev?-1:1;
    return (a->ino>b->ino)-(a->ino<b->ino);
}

static int cpio_num(const byte *p,unsigned n,unsigned radix,u64 *v) {
    *v=0;
    for (unsigned i=0;i<n;i++) {
        unsigned c=p[i],digit=c>='0' && c<='9'?c-'0':
            c>='a' && c<='f'?c-'a'+10:c>='A' && c<='F'?c-'A'+10:16;
        if (digit>=radix) return 0;
        *v=*v*radix+digit;
    }
    return 1;
}

static int cpio_magic(const byte *p) {
    return !memcmp(p,"07070",5) && (p[5]=='1' || p[5]=='2' || p[5]=='7');
}

#include "gzip_buffer.h"

static int cpio_index(Disc *d,u64 start,int rpm) {
    CpioLink *links=NULL;
    unsigned used=0,cap=0,initial=d->count;
    int err=BAD;
    u64 pos=start;
    for (unsigned record=0;record<500001;record++) {
        byte h[110],raw[4096];
        if (!disc_read(d,pos,h,76) || !cpio_magic(h)) goto done;
        int old=h[5]=='7',crc=h[5]=='2';
        u64 v[13]={0};
        if (old) {
            static const unsigned field[]={7,0,1,2,3,4,9,5,11,6};
            for (unsigned i=0,p=6;i<10;i++) {
                unsigned width=i==7 || i==9?11:6;
                if (!cpio_num(h+p,width,8,&v[field[i]])) goto done;
                p+=width;
            }
            pos+=76;
        } else {
            if (!disc_read(d,pos+76,h+76,34)) goto done;
            for (unsigned i=0;i<13;i++) if (!cpio_num(h+6+i*8,8,16,&v[i])) goto done;
            pos+=110;
        }
        u64 n=v[11],size=v[6],mode=v[1]&0170000;
        if (n<2 || n>sizeof raw || !disc_read(d,pos,raw,(size_t)n) ||
            raw[n-1] || memchr(raw,0,(size_t)n-1)) goto done;
        pos+=n;
        if (!old) pos+=(start-pos)&3;
        if (!range_ok(d,pos,size)) goto done;
        if (!strcmp((char*)raw,"TRAILER!!!")) {
            if (size || d->count==initial) goto done;
            break;
        }
        if (record==500000) goto done;
        char *name=(char*)raw;
        while (name[0]=='.' && name[1]=='/') name+=2;
        if (*name && strcmp(name,".") && (mode==0100000 || mode==0040000)) {
            wchar_t path[1024]={0};
            if (rpm) wcscpy(path,L"payload\\");
            int prefix=rpm?8:0;
            if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,path+prefix,1024-prefix)) goto done;
            DiscFile *f=tree_path(d,path,mode==0040000);
            if (!f) goto done;
            f->stamp=v[5];
            if (!f->dir) {
                if (add_piece(d,f,pos,size)) goto done;
                f->verify=crc?2:0; f->crc=(unsigned)v[12];
                if (v[4]>1) {
                    if (used==cap) {
                        cap=cap?cap*2:64;
                        CpioLink *tmp=realloc(links,cap*sizeof *tmp);
                        if (!tmp) { err=MEMORY; goto done; }
                        links=tmp;
                    }
                    links[used++]=(CpioLink){v[7]<<32|v[8],v[0],d->count-1};
                }
            }
        }
        pos+=size;
        if (!old) pos+=(start-pos)&3;
    }
    if (used) qsort(links,used,sizeof *links,link_order);
    for (unsigned i=0,j;i<used;i=j) {
        DiscFile *src=NULL;
        for (j=i;j<used && !link_order(links+i,links+j);j++) {
            DiscFile *f=d->files+links[j].index;
            if (f->size) src=f;
        }
        if (src) for (unsigned k=i;k<j;k++) {
            DiscFile *f=d->files+links[k].index;
            if (!f->size) {
                f->first=src->first; f->size=src->size;
                f->verify=src->verify; f->crc=src->crc;
            }
        }
    }
    err=0;
done:
    free(links);
    return err;
}

static int cpio_open(Archive *a,u64 start,int gzip) {
    int rpm=start!=0;
    if (a->probe && (gzip?large_gzip(a):a->length>1048576)) {
        if (gzip) return gzip_probe(a,1);
        byte header[110];
        if (!read_at(a,start,header,sizeof header)) return BAD;
        u64 length=0;
        int valid=header[5]=='7'?cpio_num(header+59,6,8,&length):cpio_num(header+94,8,16,&length);
        return valid && length>1 && length<=4096?0:BAD;
    }
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    if (start) {
        if (a->used && !memory_file(d,L"info.txt",a->info,a->used)) return MEMORY;
        if (compressed_file(d,gzip?L"payload.cpio.gz":L"payload.cpio",start,
                            a->length-start,a->length-start,0,0,0)) return BAD;
    }
    if (gzip) {
        size_t length=0;
        int err=gzip_buffer(a,start,&d->cpio,&length,1);
        d->bytes+=length;
        if (err) return err;
        start=a->length;
    }
    return cpio_index(d,start,rpm);
}
