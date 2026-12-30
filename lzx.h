// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// System FDI codec for LZX CAB data. All FDI handles are memory streams.
#include <fdi.h>
typedef struct {
    Disc *d;
    const byte *input;
    size_t size,pos[16];
    int files[16];
    unsigned serial;
    byte *data;
    size_t length,written;
    wchar_t path[900];
} CabinetInput;
static _Thread_local CabinetInput *active_cab;
static FNALLOC(cab_alloc) { return malloc(cb); }
static FNFREE(cab_free) { free(pv); }
static FNOPEN(cab_open) {
    (void)oflag; (void)pmode;
    if (strcmp(pszFile,"stream.cab")) return -1;
    for (int i=3;i<16;i++) if (!active_cab->files[i]) {
        active_cab->pos[i]=0; active_cab->files[i]=1;
        return i;
    }
    return -1;
}
static FNREAD(cab_read) {
    CabinetInput *c=active_cab;
    if (hf<3 || hf>=16) return UINT_MAX;
    if (cb>c->size-c->pos[hf]) cb=(UINT)(c->size-c->pos[hf]);
    memcpy(pv,c->input+c->pos[hf],cb);
    c->pos[hf]+=cb;
    return cb;
}
static FNWRITE(cab_write) {
    CabinetInput *c=active_cab;
    if (hf!=2 || cb>c->length-c->written) return UINT_MAX;
    memcpy(c->data+c->written,pv,cb);
    c->written+=cb;
    return cb;
}
static FNCLOSE(cab_close) {
    if (hf>=3 && hf<16) active_cab->files[hf]=0;
    return 0;
}
static FNSEEK(cab_seek) {
    CabinetInput *c=active_cab;
    if (hf<3 || hf>=16) return -1;
    int64_t p=(int64_t)(seektype==SEEK_SET?0:seektype==SEEK_CUR?c->pos[hf]:c->size)+dist;
    if (p<0 || (u64)p>c->size) return -1;
    c->pos[hf]=(size_t)p;
    return (long)p;
}
static FNFDINOTIFY(cab_event) {
    CabinetInput *c=active_cab;
    if (fdint==fdintNEXT_CABINET) return -1;
    if (fdint==fdintCOPY_FILE) {
        wchar_t name[800];
        if (c->data || pfdin->cb<0 || c->d->memory+pfdin->cb>256ULL*1024*1024 ||
            !MultiByteToWideChar((pfdin->attribs&128)?CP_UTF8:CP_ACP,0,pfdin->psz1,-1,name,800)) return -1;
        swprintf(c->path,900,L"Cabinet-%u\\%ls",c->serial,name);
        c->length=pfdin->cb; c->written=0;
        c->data=malloc(c->length+1);
        return c->data?2:-1;
    }
    if (fdint==fdintCLOSE_FILE_INFO) {
        int ok=c->data && c->written==c->length && memory_file(c->d,c->path,c->data,c->length);
        free(c->data); c->data=NULL;
        return ok;
    }
    return 0;
}
static void cab_lzx(Disc *d,const byte *b,size_t n,unsigned serial) {
    ERF error={0};
    CabinetInput c={.d=d,.input=b,.size=n,.serial=serial};
    HFDI decoder=FDICreate(cab_alloc,cab_free,cab_open,cab_read,cab_write,cab_close,cab_seek,cpuUNKNOWN,&error);
    if (!decoder) return;
    active_cab=&c;
    FDICopy(decoder,"stream.cab","",0,cab_event,NULL,&c);
    FDIDestroy(decoder);
    free(c.data);
    active_cab=NULL;
}
