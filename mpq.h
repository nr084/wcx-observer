// Read-only MPQ via the StormLib snapshot bundled by Observer.
#include <StormLib.h>
static int mpq_open(Archive *a) {
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    if (!SFileOpenArchive(a->path,0,MPQ_OPEN_READ_ONLY|MPQ_OPEN_CHECK_SECTOR_CRC,&d->mpq)) return BAD;
    SFILE_FIND_DATA entry;
    HANDLE it=SFileFindFirstFile(d->mpq,"*",&entry,NULL);
    if (!it || it==INVALID_HANDLE_VALUE) return BAD;
    int err=0;
    do {
        wchar_t name[512];
        size_t n=strnlen(entry.cFileName,MAX_PATH);
        if (n==MAX_PATH || !obs_name(name,512,(const byte*)entry.cFileName,n)) { err=BAD; break; }
        DiscFile *f=tree_path(d,name,0);
        if (!f || !(f->mpq_name=_strdup(entry.cFileName))) { err=BAD; break; }
        f->size=entry.dwFileSize;
        if (a->probe) break;
    } while (SFileFindNextFile(it,&entry));
    SFileFindClose(it);
    return err;
}
static int mpq_copy(Archive *a,DiscFile *f,HANDLE out) {
    HANDLE stream;
    if (!SFileOpenFileEx(a->disc->mpq,f->mpq_name,SFILE_OPEN_FROM_MPQ,&stream)) return READ_ERR;
    byte buf[65536];
    int rc=0;
    for (u64 left=f->size;left;) {
        DWORD n=left>sizeof buf?sizeof buf:(DWORD)left,got;
        if (!SFileReadFile(stream,buf,n,&got,NULL) || got!=n) { rc=READ_ERR; break; }
        if (out && (!WriteFile(out,buf,n,&got,NULL) || got!=n)) { rc=WRITE_ERR; break; }
        if (a->progress && !a->progress(NULL,n)) { rc=CANCEL; break; }
        left-=n;
    }
    SFileCloseFile(stream);
    return rc;
}
