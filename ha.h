// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include "ha_api.h"

typedef struct {
    byte type;
    unsigned packed, size, crc, stamp;
    u64 data;
} HaHeader;

static int ha_field(Archive *a, u64 *pos, char *out, size_t cap) {
    if (!cap || *pos >= a->length) return BAD;
    u64 start=*pos;
    while (*pos<a->length) {
        byte c;
        if (!read_at(a,(*pos)++, &c, 1)) return READ_ERR;
        if (!c) {
            u64 n=*pos-start;
            if (n>cap) return SMALL;
            if (n>1 && !read_at(a,start,out,(size_t)n-1)) return READ_ERR;
            out[n-1]=0;
            return 0;
        }
        if (*pos-start>1024) return BAD;
    }
    return BAD;
}

static int ha_name(const char *dir, const char *leaf, wchar_t *path, size_t cap) {
    if (!dir || !leaf || !path || !cap) return BAD;
    size_t used=0;
    const char *p=dir;
    for (;;) {
        const char *end=(const unsigned char *)p ? (const char *)memchr(p,0xff,strlen(p)) : NULL;
        size_t n=end?(size_t)(end-p):strlen(p);
        wchar_t component[256];
        if (!n || n>=sizeof component) return BAD;
        int decoded=MultiByteToWideChar(CP_ACP,MB_ERR_INVALID_CHARS,p,(int)n,component,
                                        (int)(sizeof component/sizeof *component)-1);
        if (!decoded) return BAD;
        component[decoded]=0;
        if (!component_ok(component)) return BAD;
        size_t got=(size_t)decoded;
        if (used && used+1>=cap) return SMALL;
        if (used) path[used++]=L'\\';
        if (used+got>=cap) return SMALL;
        memcpy(path+used,component,got*sizeof *path); used+=got;
        if (!end) break;
        p=end+1;
    }
    wchar_t component[256];
    if (!MultiByteToWideChar(CP_ACP,MB_ERR_INVALID_CHARS,leaf,-1,component,
                             (int)(sizeof component/sizeof *component)) ||
        !component_ok(component)) return BAD;
    size_t got=wcslen(component);
    if (used && used+1>=cap) return SMALL;
    if (used) path[used++]=L'\\';
    if (used+got>=cap) return SMALL;
    memcpy(path+used,component,(got+1)*sizeof *path);
    return 0;
}

static int ha_open(Archive *a) {
    byte h[4];
    if (a->length<4 || !read_at(a,0,h,4) || memcmp(h,"HA",2)) return UNKNOWN;
    byte count_bytes[2];
    if (!read_at(a,2,count_bytes,2)) return BAD;
    unsigned expected=le(count_bytes,2);
    if (expected>500000) return UNSUPPORTED;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    u64 pos=4;
    unsigned seen=0;
    while (pos<a->length && seen<expected) {
        HaHeader header;
        byte raw[17];
        if (!read_at(a,pos,raw,sizeof raw)) return BAD;
        pos+=sizeof raw;
        header.type=raw[0];
        header.packed=le(raw+1,4); header.size=le(raw+5,4);
        header.crc=le(raw+9,4); header.stamp=le(raw+13,4);
        char dir[1025],leaf[1025],method[256];
        int err=ha_field(a,&pos,dir,sizeof dir);
        if (err) return err;
        err=ha_field(a,&pos,leaf,sizeof leaf);
        if (err) return err;
        byte mlen;
        if (!read_at(a,pos++,&mlen,1) || pos+mlen>a->length) return BAD;
        if (mlen && !read_at(a,pos,method,mlen)) return BAD;
        pos+=mlen;
        header.data=pos;
        if (header.packed>a->length-pos) return BAD;
        pos+=header.packed;
        if (header.type==255) continue;
        if ((header.type>>4)!=2) return UNSUPPORTED;
        unsigned kind=header.type&15;
        if (kind>2 && kind!=14 && kind!=15) return UNSUPPORTED;
        if (kind==0 && header.packed!=header.size) return BAD;
        if (kind==14 && (header.packed || header.size)) return BAD;
        wchar_t path[1024];
        if (ha_name(dir,leaf,path,sizeof path/sizeof *path)) return BAD;
        DiscFile *f=tree_path(d,path,kind==14);
        if (!f) return BAD;
        f->stamp=header.stamp;
        if (kind==14) { f->dir=1; }
        else {
            f->size=0;
            f->stored=header.packed;
            f->crc=header.crc;
            f->ha_method=kind;
            if (add_piece(d,f,header.data,header.packed)) return BAD;
            f->size=header.size;
        }
        seen++;
    }
    if (seen!=expected || (expected && pos>a->length)) return BAD;
    return 0;
}
