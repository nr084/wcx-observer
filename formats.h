// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include <zlib.h>

static int part(Archive *a,const char *name,u64 offset,u64 size) {
    if (offset>a->length || size>a->length-offset || strlen(name)>=sizeof a->name) return BAD;
    if (a->count>=sizeof a->parts/sizeof *a->parts) return UNSUPPORTED;
    Part *p=&a->parts[a->count++];
    strcpy(p->name,name);
    p->offset=offset;
    p->size=size;
    return 0;
}

static u64 le(const byte *p,unsigned width) {
    u64 v=0;
    while (width) v=(v<<8)|p[--width];
    return v;
}

static int squash(Archive *a,u64 start) {
    byte h[96];
    if (!read_at(a,start,h,sizeof h) || memcmp(h,"hsqs",4) ||
        le(h+28,4)!=4 || !le(h+4,4)) return BAD;
    u64 used=le(h+40,8),block=le(h+12,4),log=le(h+22,2),codec=le(h+20,2);
    if (used<96 || used>a->length-start || log<12 || log>20 || block!=(1ULL<<log) ||
        le(h+64,8)<96 || le(h+64,8)>=used || le(h+72,8)>=used || le(h+72,8)<96 ||
        !codec || codec>6) return BAD;
    static const char *names[]={"","gzip","lzma","lzo","xz","lz4","zstd"};
    a->stamp=le(h+8,4);
    a->used=snprintf(a->info,sizeof a->info,
        "%s\r\nSquashFS 4.0\r\nCompression: %s\r\nInodes: %llu\r\nBlock: %llu\r\n"
        "Offset: %llu\r\nBytes used: %llu\r\n",
        start?"AppImage type 2":"SquashFS (Snap compatible)",names[codec],le(h+4,4),block,start,used);
    return part(a,"filesystem.squashfs",start,used);
}

static int appimage(Archive *a) {
    byte h[64],last[64];
    if (!read_at(a,0,h,sizeof h) || memcmp(h+8,"AI",2)) return UNKNOWN;
    if (h[10]==1) {
        byte iso[7];
        if (!read_at(a,32768,iso,7) || memcmp(iso,"\1CD001\1",7)) return BAD;
        a->used=snprintf(a->info,sizeof a->info,"AppImage type 1\r\nISO 9660\r\n");
        return part(a,"filesystem.iso",0,a->length);
    }
    if (h[10]!=2 || (h[4]!=1 && h[4]!=2) || h[5]!=1 || h[6]!=1) return UNSUPPORTED;
    int x64=h[4]==2;
    unsigned width=x64?8:4;
    u64 table=le(h+(x64?40:32),width),stride=le(h+(x64?58:46),2),count=le(h+(x64?60:48),2);
    if (!count || stride!=(x64?64:40) || table<(x64?64:52) || table>a->length ||
        stride*count>a->length-table) return BAD;
    u64 end=table+stride*count;
    if (!read_at(a,end-stride,last,(size_t)stride)) return BAD;
    u64 pos=le(last+(x64?24:16),width),size=le(last+(x64?32:20),width);
    if (pos>a->length || size>a->length-pos) return BAD;
    if (pos+size>end) end=pos+size;
    if (part(a,"runtime.elf",0,end)) return BAD;
    return squash(a,end);
}

// GVariant offsets are little endian and sized by their immediate container.
static unsigned framing(u64 size) {
    return size<=255?1:size<=65535?2:size<=UINT32_MAX?4:8;
}

static int offset_at(Archive *a,u64 pos,unsigned w,u64 *v) {
    byte buf[8];
    if (!read_at(a,pos,buf,w)) return BAD;
    *v=le(buf,w);
    return 0;
}

static int flatpak(Archive *a) {
    byte tag[15];
    u64 dict,body,prev=0;
    unsigned w=framing(a->length);
    if (!read_at(a,0,tag,15) || (le(tag+8,4)!=0xe5890001 && be(tag+8)!=0xe5890001) ||
        memcmp(tag+12,"\0u\10",3) || offset_at(a,a->length-w,w,&dict) ||
        dict<16 || dict>a->length-6*w) return BAD;
    u64 bound=a->length-6*w;
    for (unsigned i=6;i>1;--i) {
        u64 end;
        if (offset_at(a,a->length-i*w,w,&end) || end>bound || end<dict) return BAD;
        bound=end;
    }
    if (bound<((dict+7)&~7ULL)+8) return BAD;
    w=framing(dict);
    if (offset_at(a,dict-w,w,&body) || body>dict-w || (dict-body)%w ||
        (dict-body)/w>4096) return BAD;
    unsigned parts=0,seen=0;
    for (u64 i=body;i<dict;i+=w) {
        u64 begin=(prev+7)&~7ULL,end,keylen;
        if (offset_at(a,i,w,&end) || end>body || end<=begin) return BAD;
        prev=end;
        unsigned ew=framing(end-begin);
        if (end-begin<=ew || offset_at(a,end-ew,ew,&keylen) ||
            !keylen || keylen>256 || keylen>end-begin-ew) return BAD;
        char key[256];
        if (!read_at(a,begin,key,(size_t)keylen) || key[keylen-1] ||
            memchr(key,0,(size_t)keylen-1)) return BAD;
        u64 value=begin+((keylen+7)&~7ULL),stop=end-ew;
        if (value>=stop || stop-value<2) return BAD;
        if (!strcmp(key,"ref") || !strcmp(key,"metadata") || !strcmp(key,"origin")) {
            unsigned bit=!strcmp(key,"ref")?1:!strcmp(key,"metadata")?2:4;
            if ((seen&bit) || stop-value<4 || !read_at(a,stop-3,tag,3) ||
                memcmp(tag,"\0\0s",3)) return BAD;
            seen|=bit;
            if (part(a,bit==1?"ref.txt":bit==2?"metadata.ini":"origin.txt",value,stop-value-3))
                return BAD;
        } else if (!strncmp(key,"deltas/",7) && stop-value>=7 &&
                   read_at(a,stop-6,tag,6) && !memcmp(tag,"\0(yay)",6)) {
            char name[32];
            if (!read_at(a,value,tag,1)) return BAD;
            int xz=tag[0]=='x';
            if (xz && (stop-value<13 || !read_at(a,value+1,tag,6) ||
                       memcmp(tag,"\xfd" "7zXZ\0",6))) return BAD;
            snprintf(name,sizeof name,"part-%04u.%s",parts++,xz?"delta.xz":"bin");
            if (part(a,name,value+xz,stop-value-6-xz)) return UNSUPPORTED;
        }
    }
    if (!(seen&1)) return BAD;
    a->used=snprintf(a->info,sizeof a->info,"Flatpak OSTree static delta\r\nInline parts: %u\r\n",parts);
    return 0;
}

// APK v2 signature/control streams are TAR segments without end markers.
// Decode only those bounded streams. Keep the final data stream compressed.
static int apk_segment(Archive *a,u64 start,u64 *end,char *name) {
    byte in[16384],out[16384],header[512];
    z_stream z={0};
    if (inflateInit2(&z,31)!=Z_OK) return MEMORY;
    u64 pos=start;
    size_t total=0,target=0;
    const size_t output_limit=a->probe?4u*1024*1024:16u*1024*1024;
    const u64 input_limit=a->probe?8u*1024*1024:32u*1024*1024;
    int ret=BAD;
    for (;;) {
        if (!z.avail_in) {
            unsigned n=a->length-pos>sizeof in?sizeof in:(unsigned)(a->length-pos);
            if (!n || !read_at(a,pos,in,n)) break;
            pos+=n;
            z.next_in=in;
            z.avail_in=n;
        }
        z.next_out=out;
        z.avail_out=sizeof out;
        int rc=inflate(&z,Z_NO_FLUSH);
        size_t n=sizeof out-z.avail_out;
        size_t first=total;
        total+=n;
        if (total>output_limit || pos-start>input_limit) break;
        while (!name[0] && total>target) {
            size_t from=first>target?first:target;
            size_t to=total<target+512?total:target+512;
            memcpy(header+(from-target),out+(from-first),to-from);
            if (to<target+512) break;
            unsigned sum=0,stored=0;
            for (int j=0;j<512;j++) sum+=j>=148 && j<156?32:header[j];
            for (int j=148;j<156 && header[j]>='0' && header[j]<='7';j++)
                stored=8*stored+header[j]-'0';
            if (sum!=stored) goto done;
            u64 size=0;
            for (int j=124;j<136 && header[j]>='0' && header[j]<='7';j++)
                size=8*size+header[j]-'0';
            if (size>16777216) goto done;
            target+=512+(((size_t)size+511)&~(size_t)511);
            if (header[156]=='x' || header[156]=='g') continue;
            if (header[156] && header[156]!='0') goto done;
            if (!memcmp(header,".SIGN.",6)) strcpy(name,"signature.tar.gz");
            else if (!memcmp(header,".PKGINFO",9)) strcpy(name,"control.tar.gz");
            else goto done;
        }
        if (rc==Z_STREAM_END && name[0] && total>=target && !(total%512)) {
            *end=pos-z.avail_in;
            ret=0;
            break;
        }
        if (rc!=Z_OK) break;
    }
done:
    inflateEnd(&z);
    return ret;
}

// Probe one TAR block without decompressing the whole data archive on open.
static int data_start(Archive *a,u64 start) {
    byte buf[16384],block[512];
    z_stream z={0};
    if (inflateInit2(&z,31)!=Z_OK) return MEMORY;
    z.next_out=block;
    z.avail_out=sizeof block;
    int result=BAD;
    for (unsigned i=0;i<8 && start<a->length;i++) {
        unsigned n=a->length-start>sizeof buf?sizeof buf:(unsigned)(a->length-start);
        if (!read_at(a,start,buf,n)) break;
        z.next_in=buf;
        z.avail_in=n;
        start+=n;
        int rc=inflate(&z,Z_NO_FLUSH);
        if (rc!=Z_OK && rc!=Z_STREAM_END) break;
        if (!z.avail_out) { result=0; break; }
        if (rc==Z_STREAM_END) break;
    }
    inflateEnd(&z);
    return result;
}

static int alpine(Archive *a) {
    u64 pos=0,end;
    for (int i=0;i<2;i++) {
        char name[32]={0};
        int err=apk_segment(a,pos,&end,name);
        if (err) return err;
        if (i && name[0]!='c') return BAD;
        if (part(a,name,pos,end-pos)) return BAD;
        pos=end;
        if (name[0]=='c') {
            if (a->length-pos<20 || data_start(a,pos)) return BAD;
            return part(a,"data.tar.gz",pos,a->length-pos);
        }
    }
    return BAD;
}

