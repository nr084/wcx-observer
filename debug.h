// Optional diagnostics for investigating format-specific failures.
// Logging is disabled unless WCX_OBSERVER_DEBUG is set to a non-zero value.
#ifndef WCX_OBSERVER_DEBUG_H
#define WCX_OBSERVER_DEBUG_H

#include <windows.h>
#include <wchar.h>
#include <stdarg.h>

static volatile LONG wcx_debug_state=-1;
static SRWLOCK wcx_debug_lock=SRWLOCK_INIT;

static int wcx_debug_enabled(void) {
    LONG state=InterlockedCompareExchange(&wcx_debug_state,-1,-1);
    if (state!=-1) return state!=0;
    wchar_t value[16]={0};
    DWORD n=GetEnvironmentVariableW(L"WCX_OBSERVER_DEBUG",value,
                                    (DWORD)(sizeof value/sizeof *value));
    int enabled=n && value[0]!=L'0' && value[0]!=L'n' && value[0]!=L'N';
    InterlockedExchange(&wcx_debug_state,enabled?1:0);
    return enabled;
}

static void wcx_debugf(const wchar_t *format,...) {
    if (!wcx_debug_enabled() || !format) return;
    wchar_t message[2048];
    va_list ap;
    va_start(ap,format);
    int n=vswprintf(message,sizeof message/sizeof *message,format,ap);
    va_end(ap);
    if (n<0) return;
    message[(sizeof message/sizeof *message)-1]=0;
    OutputDebugStringW(message);
    OutputDebugStringW(L"\r\n");

    wchar_t path[32768]={0};
    DWORD length=GetEnvironmentVariableW(L"WCX_OBSERVER_DEBUG_LOG",path,
                                         (DWORD)(sizeof path/sizeof *path));
    if (!length || length>=sizeof path/sizeof *path) return;
    char utf8[8192];
    int utf8_bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,message,n,
                                       utf8,(int)sizeof utf8,NULL,NULL);
    if (utf8_bytes<=0) {
        utf8_bytes=WideCharToMultiByte(CP_UTF8,0,message,n,utf8,(int)sizeof utf8,NULL,NULL);
    }
    if (utf8_bytes<=0) return;
    AcquireSRWLockExclusive(&wcx_debug_lock);
    HANDLE file=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,
                            NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file!=INVALID_HANDLE_VALUE) {
        LARGE_INTEGER size={0};
        if (GetFileSizeEx(file,&size) && size.QuadPart==0) {
            static const unsigned char bom[]={0xef,0xbb,0xbf};
            DWORD written=0; WriteFile(file,bom,(DWORD)sizeof bom,&written,NULL);
        }
        DWORD written=0;
        WriteFile(file,utf8,(DWORD)utf8_bytes,&written,NULL);
        WriteFile(file,"\r\n",2,&written,NULL);
        CloseHandle(file);
    }
    ReleaseSRWLockExclusive(&wcx_debug_lock);
}

#endif
