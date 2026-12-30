// Load the actual WCX binary as a host would.
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <assert.h>
#include <wchar.h>
typedef struct { wchar_t *path; int mode,result; } Request;
typedef struct { wchar_t arc[1024],name[1024]; DWORD flags,size,high,unpacked,unpackedHigh,os,crc,date,version,method,attr,rest[256]; } Header;
static int WINAPI cancel(void *s,int n) { (void)s; assert(n>=0); return 0; }
int wmain(int argc,wchar_t **argv) {
    assert(argc>=4);
    SetErrorMode(SEM_NOGPFAULTERRORBOX);
    HMODULE dll=LoadLibraryW(argv[1]);
    assert(dll);
#define LOAD(ret,fn,args) ret (WINAPI *fn) args=(void*)GetProcAddress(dll,#fn); assert(fn)
    LOAD(void*,OpenArchiveW,(Request*));
    LOAD(int,ReadHeaderExW,(void*,Header*));
    LOAD(int,ProcessFileW,(void*,int,wchar_t*,wchar_t*));
    LOAD(int,CloseArchive,(void*));
    LOAD(void,SetProcessDataProcW,(void*,int (WINAPI *)(void*,int)));
    LOAD(BOOL,CanYouHandleThisFileW,(wchar_t*));
    LOAD(int,GetBackgroundFlags,(void));
    LOAD(int,GetPackerCaps,(void));
    assert(GetBackgroundFlags()==1 && (GetPackerCaps()&196)==196);
    if (!wcscmp(argv[3],L"bench")) {
        LARGE_INTEGER freq,t0,t1,t2,t3;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&t0);
        assert(CanYouHandleThisFileW(argv[2]));
        QueryPerformanceCounter(&t1);
        Request list={argv[2],0,0};
        void *handle=OpenArchiveW(&list);
        assert(handle);
        Header entry;
        assert(!ReadHeaderExW(handle,&entry));
        QueryPerformanceCounter(&t2);
        unsigned items=0;
        int result;
        do {
            items++;
            assert(!ProcessFileW(handle,0,NULL,NULL));
        } while (!(result=ReadHeaderExW(handle,&entry)));
        assert(result==10);
        QueryPerformanceCounter(&t3);
        PROCESS_MEMORY_COUNTERS mem={.cb=sizeof mem};
        assert(GetProcessMemoryInfo(GetCurrentProcess(),&mem,sizeof mem));
        double ms=1000.0/freq.QuadPart;
        wprintf(L"probe %.2f ms, first %.2f ms, list %.2f ms, %u entries, peak %.1f MiB\n",
            (t1.QuadPart-t0.QuadPart)*ms,(t2.QuadPart-t0.QuadPart)*ms,
            (t3.QuadPart-t0.QuadPart)*ms,items,mem.PeakWorkingSetSize/1048576.0);
        assert(!CloseArchive(handle));
        if (argc>4) assert(items==wcstoul(argv[4],NULL,10));
        FreeLibrary(dll);
        return 0;
    }
    if (!wcscmp(argv[3],L"probe-only")) {
        ULONGLONG start=GetTickCount64();
        for (int i=0;i<100;i++) assert(!CanYouHandleThisFileW(argv[2]));
        ULONGLONG elapsed=GetTickCount64()-start;
        wprintf(L"100 negative probes: %llu ms\n",(unsigned long long)elapsed);
        assert(elapsed<5000);
        FreeLibrary(dll);
        return 0;
    }
    Request d={argv[2],1,0};
    Header h;
    void *a=OpenArchiveW(&d);
    assert(!!a==!!CanYouHandleThisFileW(d.path));
    if (!wcscmp(argv[3],L"bad")) { assert(!a && d.result); return 0; }
    assert(a && !d.result);
    if (!wcscmp(argv[3],L"bad-payload")) {
        for (int i=0;i<3;i++) {
            assert(!ReadHeaderExW(a,&h));
            assert(!ProcessFileW(a,0,NULL,NULL));
        }
        assert(!ReadHeaderExW(a,&h));
        assert(ProcessFileW(a,1,NULL,NULL)==12);
        CloseArchive(a);
        FreeLibrary(dll);
        return 0;
    }
    if (!wcscmp(argv[3],L"bad-member")) {
        assert(!ReadHeaderExW(a,&h));
        assert(!ProcessFileW(a,0,NULL,NULL));
        assert(ReadHeaderExW(a,&h)==12);
        assert(ProcessFileW(a,2,NULL,NULL)==12);
        CloseArchive(a);
        FreeLibrary(dll);
        return 0;
    }
    int rc,count=0,candidate=-1;
    while (!(rc=ReadHeaderExW(a,&h))) {
        if (argc>4) assert(count+4<argc && !wcscmp(argv[count+4],h.name));
        else wprintf(L"%ls %lu\n",h.name,h.size);
        assert(h.name[0]!=L'\\' && !wcspbrk(h.name,L"/:") && !wcsstr(h.name,L"..\\"));
        if ((h.size || h.high) && !(h.attr&16)) candidate=count;
        assert(!ProcessFileW(a,2,argv[3],h.name));
        count++;
    }
    assert(rc==10 && count>=1 && (argc==4 || count==argc-4));
    assert(ReadHeaderExW(a,&h)==10);
    assert(ProcessFileW(a,0,NULL,NULL)==12);
    CloseArchive(a);
    a=OpenArchiveW(&d);
    assert(a);
    for (int i=0;i<count;i++) {
        assert(!ReadHeaderExW(a,&h));
        assert(!ProcessFileW(a,1,NULL,NULL));
    }
    CloseArchive(a);
    if (candidate>=0) {
        a=OpenArchiveW(&d);
        assert(a);
        for (int i=0;i<candidate;i++) {
            assert(!ReadHeaderExW(a,&h));
            assert(!ProcessFileW(a,0,NULL,NULL));
        }
        assert(!ReadHeaderExW(a,&h));
        SetProcessDataProcW(a,cancel);
        assert(ProcessFileW(a,2,argv[3],h.name)==21);
        CloseArchive(a);
    }
    a=OpenArchiveW(&d);
    for (int i=0;i<count;i++) {
        assert(!ReadHeaderExW(a,&h));
        assert(!ProcessFileW(a,0,NULL,NULL));
    }
    assert(ReadHeaderExW(a,&h)==10);
    CloseArchive(a);
    FreeLibrary(dll);
    return 0;
}
