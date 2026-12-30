// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
typedef int (*SdkAdd)(void *,const wchar_t *,unsigned,u64,int);
typedef int (*SdkWrite)(void *,const void *,unsigned);
extern void *sdk_open(const wchar_t *,const char *,void *,SdkAdd,int);
extern int sdk_extract(void *,unsigned,void *,SdkWrite);
static int sdk_entry(void *ctx,const wchar_t *path,unsigned index,u64 len,int dir) {
    Disc *d=ctx;
    wchar_t safe[1024];
    if (wcslen(path)>=1024) return 0;
    wcscpy(safe,path);
    for (wchar_t *p=safe;*p;p++) if (*p<32 || wcschr(L":*?\"<>|",*p)) *p=L'_';
    DiscFile *f=tree_path(d,safe,dir);
    if (!f) {
        swprintf(safe,1024,L"_items\\%08u.bin",index);
        f=tree_path(d,safe,dir);
    }
    if (!f) return 0;
    f->sdk_index=index;
    f->size=len;
    return 1;
}
static int sdk_archive(Archive *a,const char *type) {
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    d->sdk=sdk_open(a->path,type,d,sdk_entry,a->probe);
    wcx_debugf(L"sdk_archive type=%S probe=%d opened=%d count=%u",type,a->probe,d->sdk?1:0,d->count);
    if (d->sdk && (a->probe || d->count)) return 0;
    disc_close(d); a->disc=NULL;
    return UNKNOWN;
}
typedef struct { Archive *a; HANDLE out; u64 written; int rc; } SdkTarget;
static int sdk_write(void *ctx,const void *data,unsigned n) {
    SdkTarget *t=ctx;
    DWORD got;
    if (t->rc) return 0;
    if (t->a->size && n>t->a->size-t->written) t->rc=BAD;
    else if (t->out && (!WriteFile(t->out,data,n,&got,NULL) || got!=n)) t->rc=WRITE_ERR;
    else if (t->a->progress && !t->a->progress(NULL,n)) t->rc=CANCEL;
    else t->written+=n;
    return !t->rc;
}
static int sdk_transfer(Archive *a,DiscFile *file,HANDLE out) {
    SdkTarget target={a,out,0,0};
    int ok=sdk_extract(a->disc->sdk,file->sdk_index,&target,sdk_write);
    if (target.rc) return target.rc;
    return ok && (!file->size || target.written==file->size)?0:BAD;
}
static int sdk_detect(Archive *a,const byte *h) {
    byte sig[8];
    int vdi_magic=read_at(a,64,sig,4) && le(sig,4)==0xbeda107f;
    int hfs_magic=read_at(a,1024,sig,2) && (!memcmp(sig,"H+",2) || !memcmp(sig,"HX",2));
    int apfs_magic=read_at(a,32,sig,4) && !memcmp(sig,"NXSB",4);
    int vhd_footer=a->length>=512 && read_at(a,a->length-512,sig,8) && !memcmp(sig,"conectix",8);
    if (extension(a,L".iso") || extension(a,L".udf")) {
        byte tag[5];
        if (read_at(a,32769,tag,5) && (!memcmp(tag,"BEA01",5) || !memcmp(tag,"NSR0",4)) &&
            !sdk_archive(a,"Udf")) return 0;
    }
    if (!memcmp(h,"vhdxfile",8)) return sdk_archive(a,"VHDX");
    if (!memcmp(h,"KDMV",4)) return sdk_archive(a,"VMDK");
    if (!memcmp(h,"QFI\xfb",4)) return sdk_archive(a,"QCOW");
    if (!memcmp(h,"conectix",8) || vhd_footer || (extension(a,L".vhd") &&
        (!a->probe || a->length<=1024*1024))) return sdk_archive(a,"VHD");
    if (extension(a,L".vdi") && (!a->probe || a->length<=1024*1024 || vdi_magic)) return sdk_archive(a,"VDI");
    if (!memcmp(h+3,"NTFS ",5)) return sdk_archive(a,"NTFS");
    if ((extension(a,L".fat") && (!a->probe || a->length<=1024*1024 || *h==0xeb || *h==0xe9)) ||
        (extension(a,L".img") && (*h==0xeb || *h==0xe9))) {
        if (!sdk_archive(a,"FAT")) return 0;
    }
    if ((extension(a,L".hfs") || extension(a,L".hfsx")) &&
        (!a->probe || a->length<=1024*1024 || hfs_magic)) return sdk_archive(a,"HFS");
    if (extension(a,L".apfs") && (!a->probe || a->length<=1024*1024 || apfs_magic)) return sdk_archive(a,"APFS");
    if ((extension(a,L".lha") || extension(a,L".lzh")) &&
        (!a->probe || a->length<=1024*1024 || !memcmp(h,"-lh",3))) return sdk_archive(a,"Lzh");
    if (extension(a,L".img")) {
        if (apfs_magic) return sdk_archive(a,"APFS");
        if (hfs_magic) return sdk_archive(a,"HFS");
    }
    return UNKNOWN;
}
