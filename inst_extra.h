// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
static int install4j(Disc *d,u64 pos) {
    byte buf[32768];
    u64 limit=pos+(d->a->probe?524288:8388608);
    for (;;) {
        if (pos>=limit || pos+8>d->bytes) return BAD;
        size_t n=d->bytes-pos>sizeof buf?sizeof buf:(size_t)(d->bytes-pos);
        if (!read_at(d->a,pos,buf,n)) return BAD;
        size_t j=0;
        while (j+4<=n && be(buf+j)!=0xe8e413d5) j++;
        pos+=j;
        if (j+4<=n) break;
    }
    if (!read_at(d->a,pos+4,buf,4)) return BAD;
    unsigned count=be(buf);
    if (!count || count>100) return BAD;
    pos+=8;
    u64 first=pos;
    for (unsigned pass=0;pass<2;pass++) {
        u64 data=pos;
        pos=first;
        for (unsigned i=0;i<count;i++) {
            if (!read_at(d->a,pos,buf,2)) return BAD;
            unsigned n=mac16(buf);
            wchar_t name[1024];
            if (!n || n>=1024 || !read_at(d->a,pos+2,buf,n+8) || !obs_name(name,1024,buf,n)) return BAD;
            unsigned size=be(buf+n+4);
            pos+=10+n;
            if (!pass) continue;
            if (size<2 || !range_ok(d,data,size) || !read_at(d->a,data,buf,2)) return BAD;
            if (memcmp(buf,"PK",2)) {
                if (d->a->probe) return 0;
                if (size>134217728 || size<13 || !read_at(d->a,data,buf,13) || buf[0]!=0x5d) return UNSUPPORTED;
                byte *src=malloc(size);
                Buffer b={0};
                int ok=src && read_at(d->a,data,src,size) && setup_decode(src,size,&b) && memory_file(d,name,b.buf,b.len);
                free(src); free(b.buf);
                if (!ok) return BAD;
            } else if (game_file(d,name,data,size)) return BAD;
            data+=size;
        }
    }
    return 0;
}
static int vise_open(Disc *d,u64 pos,u64 end) {
    byte h[288];
    if (pos+17>end || !read_at(d->a,pos,h,16) || memcmp(h,"ESIV",4)) return BAD;
    pos+=16;
    for (unsigned step=0;;step++) {
        if (step>=4096 || !read_at(d->a,pos++,h,1)) return BAD;
        if (!*h) break;
        pos+=*h&127;
    }
    if (!read_at(d->a,pos,h,2)) return BAD;
    unsigned count=le(h,2);
    if (!count || count>4096) return BAD;
    pos+=2;
    for (unsigned i=0;i<count;i++) {
        if (!read_at(d->a,pos++,h,1)) return BAD;
        unsigned n=*h;
        wchar_t name[256];
        if (!read_at(d->a,pos,h,n+16) || !obs_name(name,256,h,n)) return BAD;
        unsigned size=le(h+n+12,4);
        pos+=n+16;
        if (!size || size>67108864 || pos+size>end || (size&1)) return BAD;
        if (d->a->probe) return 0;
        byte *src=malloc(size);
        if (!src || !read_at(d->a,pos,src,size)) { free(src); return BAD; }
        for (unsigned j=0;j<size;j+=2) { byte t=src[j]; src[j]=src[j+1]; src[j+1]=t; }
        z_stream z={0};
        z.next_in=src; z.avail_in=size;
        if (inflateInit2(&z,-15)!=Z_OK) { free(src); return BAD; }
        Buffer b={0};
        int r;
        do {
            byte block[32768];
            z.next_out=block; z.avail_out=sizeof block;
            r=inflate(&z,Z_NO_FLUSH);
            if (blast_output(&b,block,sizeof block-z.avail_out)) { r=Z_MEM_ERROR; break; }
        } while (r==Z_OK);
        inflateEnd(&z);
        free(src);
        int ok=r==Z_STREAM_END && memory_file(d,name,b.buf,b.len);
        free(b.buf);
        if (!ok) return BAD;
        pos+=size;
    }
    return 0;
}
