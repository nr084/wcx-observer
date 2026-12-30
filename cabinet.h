// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include "lzx.h"

// Decode standard embedded CAB folders using MSZIP's 32 KiB history window.
static void cabinet(Disc *d,const byte *b,size_t n,unsigned serial) {
    if (n<36 || memcmp(b,"MSCF",4) || le(b+30,2) || le(b+8,4)>n) return;
    unsigned folders=le(b+26,2),files=le(b+28,2);
    if (!folders || folders>128 || 36+folders*8>n || (u64)folders*files>2000000) return;
    for (unsigned i=0;i<folders;i++) if ((b[42+8*i]&15)>1) {
        cab_lzx(d,b,n,serial);
        return;
    }
    for (unsigned i=0;i<folders;i++) {
        const byte *folder=b+36+8*i;
        unsigned codec=le(folder+6,2),blocks=le(folder+4,2);
        size_t pos=le(folder,4),total=0;
        if (codec>1 || !blocks || blocks>4096) continue;
        byte *data=malloc(blocks*32768u);
        if (!data) return;
        int valid=1;
        for (unsigned j=0;j<blocks;j++) {
            if (pos+8>n) { valid=0; break; }
            unsigned packed=le(b+pos+4,2),size=le(b+pos+6,2);
            pos+=8;
            if (size>32768 || packed>n-pos) { valid=0; break; }
            if (!codec && packed==size) memcpy(data+total,b+pos,size);
            else if (codec==1 && packed>2 && !memcmp(b+pos,"CK",2)) {
                z_stream z={0};
                if (inflateInit2(&z,-15)!=Z_OK) { valid=0; break; }
                unsigned hist=total>32768?32768:(unsigned)total;
                if (hist) inflateSetDictionary(&z,data+total-hist,hist);
                z.next_in=(byte*)b+pos+2; z.avail_in=packed-2;
                z.next_out=data+total; z.avail_out=size;
                valid=inflate(&z,Z_FINISH)==Z_STREAM_END && z.total_out==size;
                inflateEnd(&z);
                if (!valid) break;
            } else { valid=0; break; }
            total+=size; pos+=packed;
        }
        pos=le(b+16,4);
        for (unsigned j=0;valid && j<files && pos<=n && n-pos>=17;j++) {
            const byte *r=b+pos;
            unsigned offset=le(r+4,4),size=le(r,4);
            const byte *end=memchr(r+16,0,n-pos-16);
            if (!end) break;
            pos=(size_t)(end-b)+1;
            if (le(r+8,2)!=i || offset>total || size>total-offset) continue;
            wchar_t name[800],path[900];
            if (!MultiByteToWideChar((r[15]&0x80)?CP_UTF8:CP_ACP,0,(const char*)r+16,-1,name,800)) continue;
            swprintf(path,900,L"Cabinet-%u\\%ls",serial,name);
            memory_file(d,path,data+offset,size);
        }
        free(data);
    }
}

