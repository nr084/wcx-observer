// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "debug.h"
#include "ishield_api.h"
#include "ha_api.h"

enum { END=10, MEMORY=11, BAD=12, UNKNOWN=14, OPEN_ERR=15, CREATE_ERR=16,
       READ_ERR=18, WRITE_ERR=19, SMALL=20, CANCEL=21, UNSUPPORTED=24 };
typedef unsigned char byte;
typedef uint64_t u64;
typedef int (WINAPI *Progress)(void *, int);
typedef struct { char name[32]; u64 offset,size; } Part;
typedef struct { FILE *file; u64 base; size_t size; byte data[16384]; } ReadWindow;
typedef struct { u64 pos; unsigned bytes,count; } RpmField;
typedef struct Archive {
    struct Archive *payload;
    ReadWindow windows[2];
    unsigned victim,rpm_gzip;
    RpmField rpm[7];
    u64 rpm_limit;
    struct Disc *disc;
    void *ishield;
    FILE *file;
    byte *image;
    wchar_t *path;
    u64 length, next, offset, size, stamp, packed_size;
    // Keep CanYouHandleThisFile probes bounded on slow or malformed inputs.
    u64 probe_bytes;
    unsigned probe_ops;
    WcxTick probe_start;
    char name[32];
    wchar_t ishield_name[1024];
    char info[8192];
    size_t used;
    Part parts[1024];
    size_t count,cursor;
    int ready, generated, probe, ishield_dir;
    Progress progress;
} Archive;

// Two independent read-ahead windows keep alternating metadata and data
// reads local. Large sequential transfers bypass the windows.
static int read_at(Archive *a,u64 pos,void *data,size_t n) {
    if (pos>a->length || n>a->length-pos) return 0;
    if (!n) return 1;
    if (a->probe) {
        if (++a->probe_ops>500000 || (u64)n>a->probe_bytes ||
            (WcxTick)(wcx_ticks()-a->probe_start)>2500) return 0;
        a->probe_bytes-=(u64)n;
    }
    if (a->image) {
        memcpy(data,a->image+(size_t)pos,n);
        return 1;
    }
    if (!a->file) return 0;
    if (n>4096) return !_fseeki64(a->file,pos,SEEK_SET) && fread(data,1,n,a->file)==n;
    for (unsigned i=0;i<2;i++) {
        ReadWindow *w=a->windows+i;
        if (w->file==a->file && pos>=w->base && pos-w->base+n<=w->size) {
            memcpy(data,w->data+(size_t)(pos-w->base),n);
            a->victim=i^1;
            return 1;
        }
    }
    ReadWindow *w=a->windows+a->victim;
    a->victim^=1;
    w->file=NULL;
    w->base=pos;
    size_t take=a->length-pos<sizeof w->data?(size_t)(a->length-pos):sizeof w->data;
    if (_fseeki64(a->file,pos,SEEK_SET) || fread(w->data,1,take,a->file)!=take) return 0;
    w->size=take;
    w->file=a->file;
    memcpy(data,w->data,n);
    return 1;
}

static int decimal(const byte *p, size_t n, u64 *value) {
    size_t i=0;
    *value=0;
    while (i<n && p[i]>='0' && p[i]<='9')
        *value=*value*10+(p[i++]-'0');
    if (!i) return 0;
    while (i<n && p[i]==' ') ++i;
    return i==n;
}

static int member(Archive *a) {
    byte h[60];
    if (a->next==a->length) return END;
    if (!read_at(a,a->next,h,sizeof h) || memcmp(h+58,"\x60\n",2) ||
        !decimal(h+48,10,&a->size) || !decimal(h+16,12,&a->stamp)) return BAD;
    int n=16;
    while (n && h[n-1]==' ') --n;
    if (n && h[n-1]=='/') --n;
    if (!n || h[n-1]=='.') return BAD;
    for (int i=0;i<n;i++)
        if (!h[i] || !strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._+-",h[i]))
            return BAD;
    memcpy(a->name,h,n);
    a->name[n]=0;
    char base[17];
    strcpy(base,a->name);
    base[strcspn(base,".")]=0;
    if (!_stricmp(base,"con") || !_stricmp(base,"nul") || !_stricmp(base,"aux") ||
        !_stricmp(base,"prn") || (strlen(base)==4 && (!_strnicmp(base,"com",3) ||
        !_strnicmp(base,"lpt",3)) && base[3]>='0' && base[3]<='9')) return BAD;
    a->offset=a->next+60;
    if (a->size>a->length-a->offset) return BAD;
    a->next=a->offset+a->size;
    if ((a->size&1) && a->next<a->length) {
        byte pad;
        if (!read_at(a,a->next++,&pad,1) || pad!='\n') return BAD;
    }
    return 0;
}

static uint32_t be(const byte *p) {
    return (uint32_t)p[0]<<24 | p[1]<<16 | p[2]<<8 | p[3];
}

// RPM signature and main header use a big-endian index and a separate store.
static int rpm_header(Archive *a,int signature) {
    byte h[16];
    if (!read_at(a,a->next,h,16) || memcmp(h,"\x8e\xad\xe8\x01",4)) return BAD;
    u64 count=be(h+8), bytes=be(h+12), index=a->next+16;
    u64 store=index+16*count;
    if (count>65536 || store+bytes>a->length) return BAD;
    a->next=store+bytes;
    if (signature) {
        a->next=(a->next+7)&~7ULL;
        return 0;
    }
    if (a->probe) return 0;
    static const struct { unsigned tag; const char *label; } fields[]={
        {1000,"Name"},{1001,"Version"},{1002,"Release"},{1004,"Summary"},
        {1014,"License"},{1020,"URL"},{1022,"Architecture"},
        {1124,"Format"},{1125,"Compression"},{1005,"Description"}
    };
    for (u64 i=0;i<count;i++) {
        if (!read_at(a,index+16*i,h,16)) return BAD;
        u64 off=be(h+8);
        if (off>bytes) return BAD;
        static const unsigned tags[]={1028,1030,1116,1117,1118,1034,1037};
        for (unsigned j=0;j<7;j++) if (be(h)==tags[j] && be(h+4)==(j==1?3:j==3 || j==4?8:4))
            a->rpm[j]=(RpmField){store+off,(unsigned)(bytes-off),be(h+12)};
        if (a->used==sizeof a->info-1 || (be(h+4)!=6 && be(h+4)!=9)) continue;
        for (size_t j=0;j<sizeof fields/sizeof *fields;j++) {
            if (be(h)!=fields[j].tag) continue;
            char s[4097];
            size_t n=bytes-off>4096 ? 4096 : (size_t)(bytes-off);
            if (!n || !read_at(a,store+off,s,n)) return BAD;
            s[n]=0;
            int k=snprintf(a->info+a->used,sizeof a->info-a->used,"%s: %s\r\n",fields[j].label,s);
            if (k<0) return BAD;
            if ((size_t)k>=sizeof a->info-a->used) {
                a->used=sizeof a->info-1;
                break;
            }
            a->used+=k;
        }
    }
    return 0;
}

#include "formats.h"
#include <share.h>
#include <StormLib.h>
#include "disc.h"
#include "containers.h"
#include "sdk.h"
#include "games.h"
#include "mpq.h"
#include "cpio.h"
#include "rpm_index.h"
#include "optical.h"
#include "ext.h"
#include "img.h"
#include "mail.h"
#include "dmg.h"
#include "cabinet.h"
#include "compression.h"
#include "pdf.h"
#include "pst.h"
#include "setup.h"
#include "msi.h"
#include "inst_extra.h"
#include "installers.h"
#include "ha.h"
#include "tarxz.h"

static int rpm_open(Archive *a) {
    byte h[8];
    a->next=96;
    if (rpm_header(a,1) || rpm_header(a,0) || !read_at(a,a->next,h,6)) return BAD;
    const char *suffix;
    if (!memcmp(h,"\x1f\x8b",2)) suffix=".gz";
    else if (!memcmp(h,"\xfd" "7zXZ\0",6)) suffix=".xz";
    else if (!memcmp(h,"\x28\xb5\x2f\xfd",4)) suffix=".zst";
    else if (!memcmp(h,"BZh",3)) suffix=".bz2";
    else if (!memcmp(h,"07070",5)) suffix="";
    else if (h[0]==0x5d && !h[1]) suffix=".lzma";
    else return UNSUPPORTED;
    if (a->probe) return 0;
    if (!*suffix || !strcmp(suffix,".gz")) {
        int gzip=*suffix!=0;
        byte trailer[4];
        u64 stored=a->length-a->next;
        u64 expanded=gzip && stored>=18 && read_at(a,a->length-4,trailer,4)?le(trailer,4):stored;
        if (expanded>16u*1024*1024 || stored>16u*1024*1024 || a->rpm[0].count>8192) {
            if (!rpm_list(a,gzip)) return 0;
        } else if (!cpio_open(a,a->next,gzip)) return 0;
        disc_close(a->disc); a->disc=NULL;
    }
    snprintf(a->name,sizeof a->name,"payload.cpio%s",suffix);
    return part(a,a->name,a->next,a->length-a->next);
}

static int identify(Archive *a) {
    byte h[8];
    if (!read_at(a,0,h,8)) return UNKNOWN;
    if (!memcmp(h,"HA",2)) return ha_open(a);
    if (!memcmp(h,(const byte[]){0xfd,'7','z','X','Z',0},6)) return xz_open(a);
    if (!memcmp(h,"ISc(",4) || !memcmp(h,"\x13\x5d\x65\x8c",4))
        return observer_ishield_open(a,a->probe,0,a->length);
    if (!memcmp(h,"Microsof",8)) return pdb_open(a);
    if (extension(a,L".cat")) return cat_open(a);
    if (extension(a,L".gcf")) return gcf_open(a);
    int sdk=sdk_detect(a,h);
    if (sdk!=UNKNOWN) return sdk;
    if (!memcmp(h,"MPQ\x1a",4) || !memcmp(h,"MPQ\x1b",4)) return mpq_open(a);
    if (!memcmp(h,"HM3W",4) || extension(a,L".mpq") || extension(a,L".w3m") || extension(a,L".w3x")) {
        byte tag[4];
        for (u64 off=512;off<65536 && read_at(a,off,tag,4);off+=512)
            if (!memcmp(tag,"MPQ\x1a",4)) return mpq_open(a);
    }
    if (!memcmp(h,"VPVP",4)) return game_index(a,1,0);
    if (!memcmp(h,"PACK",4)) return game_index(a,0,0);
    if (!memcmp(h,"WAD3",4) || !memcmp(h,"WAD2",4)) return game_index(a,0,1);
    if (!memcmp(h,"piZx",4)) return xzp_open(a);
    if (!memcmp(h,"VBSP",4)) return game_lumps(a,1);
    if (le(h,4)==30 && extension(a,L".bsp")) return game_lumps(a,0);
    if (le(h,4)==0x55aa1234) return valve_open(a);
    if (!memcmp(h,"_ARCHIVE",8)) return relic_open(a,extension(a,L".big"));
    if (!memcmp(h,"\xed\xab\xee\xdb",4)) return rpm_open(a);
    if (!memcmp(h,"%PDF-",5)) return pdf_open(a);
    if (extension(a,L".dmg")) return dmg_open(a);
    if (extension(a,L".img")) {
        byte tag[5];
        if (!memcmp(h,"\x1f\x8b\x08",3)) return wrapped_img(a,1);
        if (read_at(a,257,tag,5) && !memcmp(tag,"ustar",5)) return image_tar(a);
    }
    if (cpio_magic(h)) return cpio_open(a,0,0);
    if (!memcmp(h,"!BDN",4)) return pst_open(a);
    if (!memcmp(h,"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1",8)) return msi_open(a);
    if (!memcmp(h,"MSCF",4) || !memcmp(h,"MZ",2) || !memcmp(h,"GEA\0",4)) {
        int result=installer(a);
        if (result!=UNKNOWN) return result;
        disc_close(a->disc); a->disc=NULL;
        if (!memcmp(h,"MZ",2) && (!read_at(a,32769,h,5) ||
            (memcmp(h,"CD001",5) && memcmp(h,"BEA01",5) && memcmp(h,"NSR0",4)))) return UNKNOWN;
    }
    byte sb[2];
    if (extension(a,L".img") || (read_at(a,1080,sb,2) && le(sb,2)==0xef53)) {
        int err=image_fs(a);
        if (err!=UNKNOWN || a->disc) return err;
    }
    if (!memcmp(h,"PK\3\4",4)) return msix(a);
    if (!memcmp(h,"\x20\x06\x79\x19",4)) return mail_open(a,2);
    if (!memcmp(h,"From ",5)) return mail_open(a,1);
    if (extension(a,L".eml") || extension(a,L".mht") || extension(a,L".mhtml") ||
        extension(a,L".mime") || !_strnicmp((char*)h,"From:",5) ||
        !_strnicmp((char*)h,"MIME-Ver",8) || !_strnicmp((char*)h,"Content-",8)) return mail_open(a,0);
    if (!memcmp(h,"!<arch>\n",8)) {
        a->next=8;
        if (member(a) || strcmp(a->name,"debian-binary") || a->size<4 ||
            !read_at(a,a->offset,h,4) || memcmp(h,"2.0\n",4)) return UNKNOWN;
        a->next=8;
        return 0;
    }
    if (!memcmp(h,"\x7f" "ELF",4)) {
        byte magic[2];
        if (read_at(a,8,magic,2) && !memcmp(magic,"AI",2)) return appimage(a);
    }
    // IsZ validation is deliberately split from the expensive chunk-table
    // load. A large image with the IsZ header is already distinctive enough
    // for Ctrl+PgDn, while normal opening continues through disc_open.
    if (a->probe && a->length>1024*1024 && !memcmp(h,"IsZ!",4)) return 0;
    if (!memcmp(h,"hsqs",4)) return squash(a,0);
    if (!memcmp(h,"flatpak",8)) return flatpak(a);
    if (!memcmp(h,"\x1f\x8b\x08",3)) {
        const wchar_t *path=a->path;
        size_t len=wcslen(path);
        if (len>=8 && !_wcsicmp(path+len-8,L".cpio.gz")) return cpio_open(a,0,1);
        return alpine(a);
    }
    return disc_open(a);
}

static int advance(Archive *a) {
    a->ready=0;
    if (a->ishield) {
        int err=observer_ishield_next(a);
        if (err) return err;
    } else if (a->disc) {
        int err=disc_next(a);
        if (err) return err;
    } else if (!a->count) {
        int err=member(a);
        if (err) return err;
    } else {
        if (a->cursor>=a->count+(a->used!=0)) return END;
        a->generated=!a->cursor && a->used;
        if (a->generated) a->size=a->used;
        else {
            Part *p=&a->parts[a->cursor-(a->used!=0)];
            strcpy(a->name,p->name);
            a->offset=p->offset;
            a->size=p->size;
        }
        a->cursor++;
    }
    a->ready=1;
    return 0;
}
