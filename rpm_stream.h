// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include <io.h>
#include <fcntl.h>

static FILE *rpm_scratch(void) {
    wchar_t dir[MAX_PATH],path[MAX_PATH];
    DWORD n=GetTempPathW(MAX_PATH,dir);
    if (!n || n>=MAX_PATH-72) return NULL;
    for (unsigned i=0;i<16;i++) {
        swprintf(path,MAX_PATH,L"%lswcx-rpm-%lx-%lx-%llx-%u.tmp",dir,GetCurrentProcessId(),
                 GetCurrentThreadId(),(unsigned long long)GetTickCount64(),i);
        HANDLE h=CreateFileW(path,GENERIC_READ|GENERIC_WRITE|DELETE,0,NULL,CREATE_NEW,
                             FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,NULL);
        if (h==INVALID_HANDLE_VALUE) {
            if (GetLastError()!=ERROR_FILE_EXISTS) break;
            continue;
        }
        int fd=_open_osfhandle((intptr_t)h,_O_RDWR|_O_BINARY);
        if (fd<0) { CloseHandle(h); return NULL; }
        FILE *file=_fdopen(fd,"w+b");
        if (!file) _close(fd);
        return file;
    }
    return NULL;
}

static int rpm_expand(Archive *a,Archive *sub) {
    sub->file=rpm_scratch();
    if (!sub->file) return CREATE_ERR;
    z_stream z={0};
    byte in[65536],out[65536];
    if (inflateInit2(&z,31)!=Z_OK) return MEMORY;
    int err=BAD;
    u64 at=a->next;
    for (;;) {
        if (!z.avail_in) {
            unsigned n=a->length-at<sizeof in?(unsigned)(a->length-at):sizeof in;
            if (!n || !read_at(a,at,in,n)) break;
            at+=n; z.next_in=in; z.avail_in=n;
        }
        z.next_out=out; z.avail_out=sizeof out;
        int rc=inflate(&z,Z_NO_FLUSH);
        unsigned n=sizeof out-z.avail_out;
        if (sub->length+n>a->rpm_limit) break;
        if (n && fwrite(out,1,n,sub->file)!=n) { err=WRITE_ERR; break; }
        sub->length+=n;
        if (a->progress && !a->progress(NULL,0)) { err=CANCEL; break; }
        if (rc==Z_STREAM_END) {
            if (at-z.avail_in==a->length && !fflush(sub->file)) err=0;
            break;
        }
        if (rc!=Z_OK) break;
    }
    inflateEnd(&z);
    return err;
}

static void rpm_release(Archive *a) {
    Archive *sub=a->payload;
    if (!sub) return;
    disc_close(sub->disc);
    if (sub->file && sub->file!=a->file) fclose(sub->file);
    free(sub);
    a->payload=NULL;
}

static int rpm_transfer(Archive *a,DiscFile *file,HANDLE out) {
    if (!a->payload) {
        Archive *sub=a->payload=calloc(1,sizeof *sub);
        if (!sub) return MEMORY;
        int err=0;
        if (a->rpm_gzip) err=rpm_expand(a,sub);
        else { sub->file=a->file; sub->length=a->length; }
        if (!err && !new_tree(sub)) err=MEMORY;
        if (!err) err=cpio_index(sub->disc,a->rpm_gzip?0:a->next,0);
        if (err) { rpm_release(a); return err; }
    }
    Archive *sub=a->payload;
    Disc *d=sub->disc;
    const wchar_t *path=file->path+8;
    unsigned match=d->slots[path_slot(d,path,2*d->capacity-1)];
    if (!match) return BAD;
    DiscFile *entry=d->files+match-1;
    if (entry->dir || entry->size!=file->size || wcscmp(entry->path,path)) return BAD;
    sub->cursor=match;
    sub->progress=a->progress;
    sub->size=entry->size;
    return transfer(sub,out);
}
