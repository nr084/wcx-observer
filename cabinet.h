// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// Microsoft Cabinet reader. FDI handles Quantum and LZX. The small native
// reader below handles stored and MSZIP folders so paths are indexed even when
// a CAB uses reserved header bytes or a non-zero folder offset.
#include "lzx.h"

typedef struct {
    u64 start;
    unsigned blocks, codec;
    byte *data;
    u64 size;
} CabFolder;

static int cab_reserved_string(const byte *b,size_t n,size_t *pos) {
    size_t start=*pos;
    while (*pos<n && b[(*pos)++]) {}
    return *pos<=n && *pos>start && b[*pos-1]==0;
}

static int cab_utf8_name(const byte *raw,size_t n,unsigned attrs,wchar_t *name,size_t cap) {
    if (!n || n>=1024 || n>=cap) return BAD;
    char text[1024];
    memcpy(text,raw,n); text[n]=0;
    UINT cp=(attrs&0x80)?CP_UTF8:CP_ACP;
    if (!MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,text,-1,name,(int)cap)) return BAD;
    if (!*name || wcslen(name)>=cap) return BAD;
    return 0;
}

static int cab_folder_data(Disc *d,const byte *b,size_t n,CabFolder *folder,unsigned reserve) {
    (void)d;
    u64 pos=folder->start,total=0;
    if (!folder->blocks || folder->blocks>100000) return BAD;
    for (unsigned j=0;j<folder->blocks;j++) {
        if (pos+8+reserve>n) return BAD;
        unsigned packed=le(b+pos+4,2),size=le(b+pos+6,2);
        pos+=8;
        if (pos+reserve>n || packed>n-pos-reserve || size>32768) return BAD;
        if (total+size>256ULL*1024*1024) return UNSUPPORTED;
        if (total+size>folder->size) {
            u64 next=folder->size?folder->size*2:32768;
            while (next<total+size) next*=2;
            if (next>256ULL*1024*1024) next=256ULL*1024*1024;
            byte *p=realloc(folder->data,(size_t)next);
            if (!p) return MEMORY;
            folder->data=p; folder->size=next;
        }
        const byte *input=b+pos;
        unsigned codec=folder->codec&15;
        int ok=0;
        if (codec==0 && packed==size) {
            memcpy(folder->data+total,input,size); ok=1;
        } else if (codec==1 && packed>=2 && input[0]=='C' && input[1]=='K') {
            z_stream z={0};
            if (inflateInit2(&z,-15)==Z_OK) {
                unsigned history=total>32768?32768:(unsigned)total;
                if (!history || inflateSetDictionary(&z,folder->data+total-history,history)==Z_OK) {
                    z.next_in=(byte *)input+2; z.avail_in=packed-2;
                    z.next_out=folder->data+total; z.avail_out=size;
                    ok=inflate(&z,Z_FINISH)==Z_STREAM_END && z.total_out==size && !z.avail_in;
                }
                inflateEnd(&z);
            }
        }
        if (!ok) { free(folder->data); folder->data=NULL; return BAD; }
        total+=size;
        pos+=packed+reserve;
    }
    folder->size=total;
    return 0;
}

static int cab_native(Disc *d,const byte *b,size_t n,unsigned serial) {
    if (n<36 || memcmp(b,"MSCF",4)) return BAD;
    u64 cabinet_size=le(b+8,4),files_offset=le(b+16,4);
    unsigned folders=le(b+26,2),files=le(b+28,2),flags=le(b+30,2);
    if (!cabinet_size || cabinet_size>n || cabinet_size<36 || !folders ||
        folders>100000 || files>500000 || files_offset<36 || files_offset>=cabinet_size)
        return BAD;
    size_t pos=36;
    if (flags&1) {
        if (!cab_reserved_string(b,(size_t)cabinet_size,&pos) ||
            !cab_reserved_string(b,(size_t)cabinet_size,&pos)) return BAD;
    }
    if (flags&2) {
        if (!cab_reserved_string(b,(size_t)cabinet_size,&pos) ||
            !cab_reserved_string(b,(size_t)cabinet_size,&pos)) return BAD;
    }
    unsigned header_reserve=0,folder_reserve=0,data_reserve=0;
    if (flags&4) {
        if (pos+6>cabinet_size) return BAD;
        header_reserve=le(b+pos,2); folder_reserve=le(b+pos+2,2); data_reserve=le(b+pos+4,2);
        pos+=6;
        if (pos+header_reserve>cabinet_size) return BAD;
        pos+=header_reserve;
    }
    CabFolder *table=calloc(folders,sizeof *table);
    if (!table) return MEMORY;
    int result=BAD;
    for (unsigned i=0;i<folders;i++) {
        if (pos+8+folder_reserve>cabinet_size) goto done;
        table[i].start=le(b+pos,4); table[i].blocks=le(b+pos+4,2); table[i].codec=le(b+pos+6,2);
        pos+=8+folder_reserve;
        if (table[i].start>=cabinet_size || !table[i].blocks ||
            ((table[i].codec&15)!=0 && (table[i].codec&15)!=1)) goto done;
    }
    for (unsigned i=0;i<folders;i++) {
        int err=cab_folder_data(d,b,(size_t)cabinet_size,&table[i],data_reserve);
        if (err) { result=err; goto done; }
    }
    pos=files_offset;
    for (unsigned i=0;i<files;i++) {
        if (pos+16>=cabinet_size) goto done;
        u64 size=le(b+pos,4),offset=le(b+pos+4,4);
        unsigned folder=le(b+pos+8,2),attrs=le(b+pos+14,2);
        const byte *end=memchr(b+pos+16,0,(size_t)cabinet_size-pos-16);
        if (!end || end==b+pos+16) goto done;
        wchar_t raw[1024],path[1100];
        if (cab_utf8_name(b+pos+16,(size_t)(end-(b+pos+16)),attrs,raw,1024)) goto done;
        swprintf(path,sizeof path/sizeof *path,L"Cabinet-%u\\%ls",serial,raw);
        pos=(size_t)(end-b)+1;
        if (folder>=folders || folder>=0xfffd || offset>table[folder].size ||
            size>table[folder].size-offset) continue;
        if (attrs&0x10) {
            if (!tree_path(d,path,1)) goto done;
            continue;
        }
        if (!memory_file(d,path,table[folder].data+offset,(size_t)size)) goto done;
    }
    result=d->count?0:BAD;
done:
    for (unsigned i=0;i<folders;i++) free(table[i].data);
    free(table);
    return result;
}

static void cabinet(Disc *d,const byte *b,size_t n,unsigned serial) {
    if (n<36 || memcmp(b,"MSCF",4) || le(b+8,4)>n || !le(b+26,2) || !le(b+28,2)) return;
    unsigned folders=le(b+26,2);
    int native=1;
    for (unsigned i=0;i<folders;i++) {
        // The folder table may be preceded by reserved fields. FDI is the
        // reliable path for Quantum and LZX, which are not decoded natively.
        u64 off=le(b+36+8ULL*i,4);
        if (off+8>n) { native=0; break; }
        if ((le(b+36+8ULL*i+6,2)&15)>1) { native=0; break; }
    }
    if (!native) {
        cab_lzx(d,b,n,serial);
        return;
    }
    unsigned before=d->count;
    if (cab_native(d,b,n,serial) && d->count==before) {
        // Some old CAB writers put a reserved header in front of the folder
        // table. FDI understands that layout and remains our safe fallback.
        cab_lzx(d,b,n,serial);
    }
}
