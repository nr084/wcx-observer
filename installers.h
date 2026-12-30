// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// PE inspection is byte-based. No executable image is mapped as code.
#include "lzge.h"
static int gea_blocks(Disc *d,const wchar_t *path,u64 pos,u64 stored,u64 size,unsigned block) {
    if (size>128*1024*1024 || stored>128*1024*1024 || !block) return UNSUPPORTED;
    byte *input=malloc((size_t)stored+1),*output=malloc((size_t)size+1);
    int err=BAD;
    if (!input || !output || !read_at(d->a,pos,input,(size_t)stored)) goto done;
    unsigned at=0,produced=0;
    while (at<stored && produced<size) {
        if (stored-at<5) goto done;
        unsigned kind=(input[at]>>4)&7,remain=le(input+at+1,4);
        at+=5;
        if (!remain || remain>stored-at) goto done;
        while (remain && produced<size) {
            unsigned n=remain<block?remain:block;
            unsigned want=size-produced<block?(unsigned)(size-produced):block;
            if (!kind) {
                if (n!=want) goto done;
                memcpy(output+produced,input+at,n);
            } else if (kind==1) {
                if (!lzge(input+at,n,output+produced,want)) goto done;
            } else { err=UNSUPPORTED; goto done; }
            at+=n; remain-=n; produced+=want;
        }
    }
    if (produced==size && at==stored) err=memory_file(d,path,output,produced)?0:MEMORY;
done:
    free(input); free(output);
    return err;
}

static int gea_string(Reader *r,wchar_t *name) {
    const byte *end=memchr(r->p,0,r->end-r->p);
    if (!end || end-r->p>=1024) return 0;
    int ok=!name || MultiByteToWideChar(CP_ACP,0,(const char*)r->p,-1,name,512);
    r->p=end+1;
    return ok;
}

static int gentee(Disc *d,u64 base) {
    byte h[73];
    if (!read_at(d->a,base,h,sizeof h) || memcmp(h,"GEA\0",4) || h[10]!=1) return UNKNOWN;
    unsigned flags=le(h+20,4),header=le(h+26,4),infosize=le(h+38,4);
    u64 length=le(h+42,8);
    if (header<74 || header>32*1024*1024 || !range_ok(d,base,header)) return BAD;
    if (d->a->probe && d->bytes>1048576 && !(flags&1) && !le(h+66,4)) return 0;
    if (flags&1 || le(h+66,4)) {
        if (length<header || !range_ok(d,base,length)) return BAD;
        if (!base) return UNSUPPORTED;
        return compressed_file(d,L"setup.gea",base,length,length,0,0,0);
    }
    byte *data=malloc(header);
    if (!data || !read_at(d->a,base,data,header)) { free(data); return BAD; }
    Reader r={data+73,data+header,0};
    int err=BAD;
    if (!gea_string(&r,NULL) || !infosize || infosize>32*1024*1024) goto done;
    if (flags&2) {
        byte *index=malloc(infosize);
        if (!index || !lzge(r.p,r.end-r.p,index,infosize)) { free(index); goto done; }
        free(data); data=index; r.p=data;
    } else if (infosize>(size_t)(r.end-r.p)) goto done;
    r.end=r.p+infosize;
    u64 pos=base+header;
    unsigned block=h[71]*262144u;
    wchar_t folder[512]={0};
    while (r.p<r.end) {
        unsigned bits=number(&r,2); number(&r,8);
        u64 size=number(&r,4),packed=number(&r,4);
        number(&r,4);
        if (bits&1) number(&r,4);
        if (bits&32) number(&r,8);
        if (bits&64) number(&r,4);
        if (bits&128) number(&r,4);
        wchar_t name[512],path[1024];
        if (r.invalid || !gea_string(&r,name) || !component_ok(name) ||
            ((bits&16) && !gea_string(&r,folder)) || !range_ok(d,pos,packed)) goto done;
        swprintf(path,1024,L"%ls%ls%ls",folder,*folder?L"\\":L"",name);
        u64 end=pos+packed,at=pos,total=0;
        while (at<end) {
            if (end-at<5 || !read_at(d->a,at,h,5) || (h[0]&0x70)) break;
            unsigned n=le(h+1,4);
            if (n>end-at-5) break;
            total+=n; at+=5+n;
        }
        if (at==end && total==size) {
            DiscFile *f=tree_path(d,path,0);
            if (!f) goto done;
            while (pos<end) {
                if (!read_at(d->a,pos,h,5) || add_piece(d,f,pos+5,le(h+1,4))) goto done;
                pos+=5+le(h+1,4);
            }
        } else {
            if (gea_blocks(d,path,pos,packed,size,block)) {
                if (wcslen(path)>1015) goto done;
                wcscat(path,L".packed");
                if (compressed_file(d,path,pos,packed,packed,0,0,0)) goto done;
            }
        }
        pos=end;
    }
    err=d->count?0:BAD;
done:
    free(data);
    return err;
}

static int wise_members(Disc *d,u64 pos) {
    byte h[1024];
    for (unsigned i=0;i<100000 && read_at(d->a,pos,h,30);i++) {
        if (memcmp(h,"PK\3\4",4)) break;
        unsigned name=le(h+26,2),extra=le(h+28,2),method=le(h+8,2),crc=le(h+14,4);
        u64 packed=le(h+18,4),size=le(h+22,4);
        if ((h[6]&9) || (method && method!=8) || name>=sizeof h || (!method && packed!=size)) return BAD;
        pos+=30;
        if (!read_at(d->a,pos,h,name)) return BAD;
        h[name]=0;
        wchar_t path[1024];
        if (!name) swprintf(path,1024,L"file-%05u.bin",i);
        else if (!MultiByteToWideChar(CP_ACP,0,(char*)h,-1,path,1024)) return BAD;
        pos+=name+extra;
        if (d->a->probe) return range_ok(d,pos,packed)?0:BAD;
        if (compressed_file(d,path,pos,packed,size,method,crc,1)) return BAD;
        pos+=packed;
    }
    return d->count?0:UNKNOWN;
}

// Classic Wise archives store a CRC after each independent raw DEFLATE stream.
static int wise_deflate(Disc *d,u64 pos) {
    byte input[8192],out[16384],tail[4];
    u64 budget=d->a->probe?256ULL*1024:8ULL*1024*1024;
    u64 limit=pos+(d->a->probe?65536:512);
    unsigned reads=0;
    while (budget && pos<d->bytes && (d->count || pos<limit)) {
        z_stream z={0};
        if (inflateInit2(&z,-15)!=Z_OK) return MEMORY;
        u64 at=pos,size=0;
        unsigned crc=0;
        int rc=Z_OK;
        while (rc==Z_OK && budget) {
            if (!z.avail_in) {
                unsigned n=d->bytes-at<sizeof input?(unsigned)(d->bytes-at):sizeof input;
                if (!n || ++reads>(d->a->probe?64:4096) || !read_at(d->a,at,input,n)) break;
                at+=n; z.next_in=input; z.avail_in=n;
            }
            z.next_out=out; z.avail_out=sizeof out;
            rc=inflate(&z,Z_NO_FLUSH);
            unsigned n=sizeof out-z.avail_out;
            crc=crc32(crc,out,n);
            size+=n; budget-=n<budget?n:budget;
        }
        at-=z.avail_in;
        inflateEnd(&z);
        if (rc!=Z_STREAM_END || !read_at(d->a,at,tail,4) || crc!=le(tail,4)) {
            if (d->count) break;
            pos++;
            continue;
        }
        wchar_t name[48];
        swprintf(name,48,L"file-%05u.bin",d->count);
        if (compressed_file(d,name,pos,at-pos,size,8,crc,1)) return BAD;
        if (d->a->probe) return 0;
        if (d->count==1) { budget=256ULL*1024*1024; reads=0; }
        pos=at+4;
    }
    return d->count?0:UNKNOWN;
}

static int embedded_cab(Disc *d,u64 pos) {
    byte h[36];
    if (!range_ok(d,pos,sizeof h) || !read_at(d->a,pos,h,sizeof h)) return UNKNOWN;
    unsigned size=le(h+8,4),offset=le(h+16,4);
    if (memcmp(h,"MSCF",4) || le(h+4,4) || size<44 || offset<36 || offset>=size ||
        !le(h+26,2) || !le(h+28,2) || !range_ok(d,pos,size)) return UNKNOWN;
    if (pos && compressed_file(d,L"setup.cab",pos,size,size,0,0,0)) return BAD;
    if (d->a->probe) return 0;
    if (size<=128u*1024*1024) {
        byte *buf=malloc(size);
        if (!buf) return MEMORY;
        if (read_at(d->a,pos,buf,size)) cabinet(d,buf,size,1);
        free(buf);
    }
    return d->count?0:UNSUPPORTED;
}

// Advanced Installer single-file bootstrapper, 32-bit directory offsets.
static int advanced_sfx(Disc *d,u64 overlay,u64 end) {
    byte h[74];
    if (end<74 || !read_at(d->a,end-74,h,74) || memcmp(h+64,"ADVINSTSFX",10)) return UNKNOWN;
    u64 limit=end-74,pos=le(h+20,4),last=overlay;
    unsigned count=le(h+8,4);
    if (!count || count>16384 || le(h+16,4)!=limit || le(h+24,4)!=overlay ||
        pos<overlay || pos>=limit || limit-pos>16777216) return BAD;
    u64 table=pos;
    for (unsigned i=0;i<count;i++) {
        if (pos+24>limit || !read_at(d->a,pos,h,24)) return BAD;
        u64 size=le(h+12,4),start=le(h+16,4);
        unsigned chars=le(h+20,4);
        pos+=24;
        wchar_t name[1024];
        if (!chars || chars>=1024 || pos+chars*2>limit || start<last || start>table ||
            size>table-start || !read_at(d->a,pos,name,chars*2)) return BAD;
        name[chars]=0;
        if (wcslen(name)!=chars) return BAD;
        pos+=chars*2;
        last=start+size;
        DiscFile *f=tree_path(d,name,0);
        if (!f || add_piece(d,f,start,size)) return BAD;
        // Restore complemented first sectors of Advanced Installer members.
        if (size>=512 && read_at(d->a,start,h,8) &&
            (!memcmp(h,"\x2f\x30\xee\x1f\x5e\x4e\xe5\x1e",8) ||
             !memcmp(h,"\xb2\xac\xbc\xb9\xff\xff\xff\xff",8))) f->ai_header=1;
        if (d->a->probe) return 0;
    }
    return pos==limit?0:BAD;
}

static int installer(Archive *a) {
    byte h[1024];
    if (!read_at(a,0,h,64)) return BAD;
    if (!memcmp(h,"MZ",2)) {
        int is=observer_ishield_open(a,a->probe,0,a->length);
        if (is!=UNKNOWN) return is;
    }
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    if (!memcmp(h,"MSCF",4)) return embedded_cab(d,0);
    if (!memcmp(h,"GEA\0",4)) return gentee(d,0);
    if (memcmp(h,"MZ",2)) return UNKNOWN;
    u64 pe=le(h+60,4),overlay=0,resource=0,end=a->length;
    int wise=0;
    if (read_at(a,pe,h,24) && !memcmp(h,"PE\0\0",4)) {
        unsigned count=le(h+6,2);
        if (count>128) return BAD;
        unsigned optional=le(h+20,2);
        u64 table=pe+24+optional;
        if (optional>=136 && read_at(a,pe+24,h,2)) {
            unsigned cert=le(h,2)==0x20b?144:128;
            if (optional>=cert+8 && read_at(a,pe+24+cert,h,8)) {
                u64 p=le(h,4),len=le(h+4,4);
                if (p && len>=8 && range_ok(d,p,len)) end=p;
            }
        }
        for (unsigned i=0;i<count;i++) {
            if (!read_at(a,table+i*40,h,40)) return BAD;
            u64 at=le(h+20,4),len=le(h+16,4);
            if (!range_ok(d,at,len)) return BAD;
            if (len && at+len>overlay) overlay=at+len;
            if (!memcmp(h,".rsrc",5)) resource=at;
            if (!memcmp(h,".WISE",5) && len>=32) wise=1;
        }
    }
    const u64 candidates[]={0x8000,0x12000,0x15000,0x1a000,overlay};
    for (unsigned i=0;i<5;i++) {
        u64 off=candidates[i];
        if (!off || off+16>end || !read_at(a,off,h,16)) continue;
        if (!memcmp(h,"\xe0\xe1\xe2\xe3\xe4\xe5\xe6\xe7",8))
            return setup_factory(d,off,le(h+8,4)>100?7:i==0?5:6);
        if (!memcmp(h,"\xe0\xe0\xe1\xe1\xe2\xe2\xe3\xe3\xe4\xe4\xe5\xe5\xe6\xe6\xe7\xe7",16))
            return setup_factory(d,off,8);
    }
    if (!overlay || overlay>=end) return UNKNOWN;
    // The PE certificate table uses a file offset. Never parse a signature as an overlay.
    d->bytes=end;
    if (end>=8 && read_at(a,end-8,h,8) && !memcmp(h,"ESIV",4)) return vise_open(d,le(h+4,4),end-8);
    if (overlay+28<=end && read_at(a,overlay,h,28) && le(h+4,4)==0xdeadbeef && !memcmp(h+8,"NullsoftInst",12)) {
        disc_close(d); a->disc=NULL;
        return sdk_archive(a,"Nsis");
    }
    int ai=advanced_sfx(d,overlay,end);
    if (ai!=UNKNOWN) return ai;
    unsigned skip=0;
    unsigned n=end-overlay>64?64:(unsigned)(end-overlay);
    if (!read_at(a,overlay,h,n)) return UNKNOWN;
    if (n>=4 && be(h)==0xd513e4e8) return install4j(d,overlay+4);
    while (skip+4<=n && !h[skip] && skip<16) skip++;
    if (skip+4<=n && !memcmp(h+skip,"MSCF",4)) return embedded_cab(d,overlay+skip);
    if (n>=4 && !memcmp(h,"GEA\0",4)) {
        if (a->probe) return n>=50 && h[10]==1 && le(h+26,4)>=74 && le(h+26,4)<=end-overlay?0:UNKNOWN;
        return gentee(d,overlay);
    }
    // Read bounded windows, including the resource section, rather than doing
    // thousands of seeks through code or scanning the payload for strings.
    // Ctrl+PgDn calls the probe path repeatedly. Keep that path to small
    // metadata windows so a large EXE on a network share stays responsive.
    byte window[65536];
    size_t window_size=a->probe?4096:sizeof window;
    u64 windows[]={a->probe?resource:0,
                   overlay>window_size?overlay-window_size:0,
                   resource};
    for (unsigned i=0;i<3 && !wise;i++) {
        u64 off=windows[i];
        if ((i && !off) || off>=overlay) continue;
        size_t bytes=overlay-off>window_size?window_size:(size_t)(overlay-off);
        if (!read_at(a,off,window,bytes)) return BAD;
        for (size_t j=0;j<bytes;j++) {
            if (window[j]!='W') continue;
            const char *tags[]={"Wise Installer","Wise Installation","Wise Solutions","Wise Setup","WISE Installation"};
            for (unsigned t=0;t<sizeof tags/sizeof *tags;t++) {
                size_t len=strlen(tags[t]);
                if (bytes-j<len) continue;
                int match=!memcmp(window+j,tags[t],len);
                if (!match && bytes-j>=2*len && !window[j+1]) {
                    size_t k=0;
                    while (k<len && window[j+2*k]==(byte)tags[t][k] && !window[j+2*k+1]) k++;
                    match=k==len;
                }
                if (match) { wise=1; break; }
            }
            if (wise) break;
        }
    }
    if (wise && n>=4 && !memcmp(h,"PK\3\4",4))
        return wise_members(d,overlay);
    if (wise) return wise_deflate(d,overlay);
    return UNKNOWN;
}
