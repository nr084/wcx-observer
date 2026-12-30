// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include <msiquery.h>
static void msi_table(Disc *d,MSIHANDLE db,const wchar_t *table) {
    wchar_t query[256];
    swprintf(query,256,L"SELECT * FROM %lc%ls%lc",96,table,96);
    MSIHANDLE view=0,row=0;
    if (MsiDatabaseOpenViewW(db,query,&view)!=ERROR_SUCCESS) return;
    Buffer b={0};
    if (MsiViewExecute(view,0) || MsiViewGetColumnInfo(view,MSICOLINFO_NAMES,&row)) goto done;
    do {
        unsigned fields=MsiRecordGetFieldCount(row);
        for (unsigned i=1;i<=fields;i++) {
            wchar_t val[4096];
            DWORD n=4096;
            if (MsiRecordGetStringW(row,i,val,&n)) goto done;
            for (DWORD k=0;k<n;k++) if (val[k]=='\r' || val[k]=='\n' || val[k]=='\t') val[k]=' ';
            byte data[16384];
            int len=WideCharToMultiByte(CP_UTF8,0,val,(int)n,(char*)data,16380,NULL,NULL);
            if (i<fields) data[len++]='\t';
            else { data[len++]='\r'; data[len++]='\n'; }
            if (b.len>33554432 || blast_output(&b,data,(unsigned)len)) goto done;
        }
        MsiCloseHandle(row); row=0;
    } while (MsiViewFetch(view,&row)==ERROR_SUCCESS);
    swprintf(query,256,L"%ls.tsv",table);
    if (b.len) memory_file(d,query,b.buf,b.len);
done:
    if (row) MsiCloseHandle(row);
    MsiCloseHandle(view);
    free(b.buf);
}
static int msi_open(Archive *a) {
    MSIHANDLE db=0,view=0,row=0;
    // MSI itself is a strong handler, while arbitrary OLE files can be very
    // large office documents. Avoid handing those files to Windows Installer
    // during a type probe where it may parse the whole compound document.
    if (a->probe && a->length>16u*1024*1024 &&
        !extension(a,L".msi") && !extension(a,L".msp") && !extension(a,L".mst"))
        return UNKNOWN;
    if (MsiOpenDatabaseW(a->path,MSIDBOPEN_READONLY,&db)) return UNKNOWN;
    if (a->probe) { MsiCloseHandle(db); return 0; }
    Disc *d=new_tree(a);
    if (!d) { MsiCloseHandle(db); return MEMORY; }
    msi_table(d,db,L"Property");
    msi_table(d,db,L"Directory");
    msi_table(d,db,L"Component");
    msi_table(d,db,L"File");
    msi_table(d,db,L"Media");
    unsigned serial=0;
    if (!MsiDatabaseOpenViewW(db,L"SELECT * FROM _Streams",&view) && !MsiViewExecute(view,0)) {
        while (!MsiViewFetch(view,&row)) {
            wchar_t name[256],path[300];
            DWORD n=256;
            if (!MsiRecordGetStringW(row,1,name,&n) && component_ok(name)) {
                swprintf(path,300,L"Streams\\%ls",name);
                DiscFile *f=tree_path(d,path,0);
                if (!f || !(f->stream_name=_wcsdup(name))) break;
                unsigned size=MsiRecordDataSize(row,2);
                f->size=size;
                byte sig[4];
                DWORD got=4;
                if (size>=36 && size<=134217728 && d->memory+size<=268435456 &&
                    !MsiRecordReadStream(row,2,(char*)sig,&got) && got==4 && !memcmp(sig,"MSCF",4)) {
                    byte *buf=malloc(size);
                    if (buf) {
                        memcpy(buf,sig,4);
                        got=size-4;
                        if (!MsiRecordReadStream(row,2,(char*)buf+4,&got) && got==size-4)
                            cabinet(d,buf,size,++serial);
                        free(buf);
                    }
                }
            }
            MsiCloseHandle(row); row=0;
        }
    }
    if (row) MsiCloseHandle(row);
    if (view) MsiCloseHandle(view);
    MsiCloseHandle(db);
    return d->count?0:BAD;
}
static int msi_copy(Archive *a,DiscFile *file,HANDLE out) {
    MSIHANDLE db=0,view=0,row=0,param=0;
    int err=READ_ERR;
    if (MsiOpenDatabaseW(a->path,MSIDBOPEN_READONLY,&db)) return err;
    param=MsiCreateRecord(1);
    if (!param || MsiRecordSetStringW(param,1,file->stream_name) ||
        MsiDatabaseOpenViewW(db,L"SELECT * FROM _Streams WHERE Name = ?",&view) ||
        MsiViewExecute(view,param) || MsiViewFetch(view,&row)) goto done;
    for (u64 left=file->size;left;) {
        char buf[65536];
        DWORD n=left>sizeof buf?sizeof buf:(DWORD)left,got;
        if (MsiRecordReadStream(row,2,buf,&n) || !n) goto done;
        if (out && (!WriteFile(out,buf,n,&got,NULL) || got!=n)) { err=WRITE_ERR; goto done; }
        if (a->progress && !a->progress(NULL,n)) { err=CANCEL; goto done; }
        left-=n;
    }
    err=0;
done:
    if (row) MsiCloseHandle(row);
    if (view) MsiCloseHandle(view);
    if (param) MsiCloseHandle(param);
    MsiCloseHandle(db);
    return err;
}
