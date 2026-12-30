// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// Large wrapped images and CPIO files need only a bounded prefix during
// content detection. Full validation still runs when the archive is opened.
static int gzip_probe(Archive *a,int cpio) {
    byte src[8192],head[4096];
    z_stream z={0};
    if (inflateInit2(&z,31)!=Z_OK) return MEMORY;
    z.next_out=head; z.avail_out=sizeof head;
    for (u64 pos=0;pos<a->length && pos<131072 && z.avail_out;) {
        unsigned n=a->length-pos<sizeof src?(unsigned)(a->length-pos):sizeof src;
        if (!read_at(a,pos,src,n)) break;
        pos+=n; z.next_in=src; z.avail_in=n;
        if (inflate(&z,Z_NO_FLUSH)!=Z_OK) break;
    }
    unsigned n=sizeof head-z.avail_out;
    inflateEnd(&z);
    if (cpio) return n>=76 && cpio_magic(head)?0:UNKNOWN;
    if (n>=512 && (!memcmp(head+257,"ustar",5) || le(head+510,2)==0xaa55)) return 0;
    if (n>=1082 && le(head+1080,2)==0xef53) return 0;
    return UNKNOWN;
}

static int large_gzip(Archive *a) {
    byte size[4];
    return a->length>1048576 || (a->length>=18 &&
        read_at(a,a->length-4,size,4) && le(size,4)>1048576);
}

// Decode a single gzip member with CRC and size validation. Caller frees the buffer.
static int gzip_buffer(Archive *a,u64 at,byte **buffer,size_t *length,int require_cpio) {
    z_stream z={0};
    byte in[65536];
    unsigned capacity=0,used=0;
    const unsigned limit=(require_cpio && at?16u:256u)*1024*1024;
    if (inflateInit2(&z,31)!=Z_OK) return MEMORY;
    int err=BAD;
    for (;;) {
        if (!z.avail_in) {
            unsigned n=a->length-at<sizeof in?(unsigned)(a->length-at):sizeof in;
            if (!n || !read_at(a,at,in,n)) break;
            at+=n; z.next_in=in; z.avail_in=n;
        }
        if (used==capacity) {
            if (capacity>=limit) break;
            capacity=capacity?capacity*2:65536;
            byte *tmp=realloc((*buffer),capacity);
            if (!tmp) { err=MEMORY; break; }
            (*buffer)=tmp;
        }
        z.next_out=(*buffer)+used; z.avail_out=capacity-used;
        int rc=inflate(&z,Z_NO_FLUSH);
        used=capacity-z.avail_out;
        if (require_cpio && used>=6 && !cpio_magic((*buffer))) break;
        if (rc==Z_STREAM_END) {
            if (used>=6 && at-z.avail_in==a->length) { *length=used; err=0; }
            break;
        }
        if (rc!=Z_OK) break;
    }
    inflateEnd(&z);
    return err;
}
