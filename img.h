// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// Some update images are gzip-compressed TAR bundles of ext partitions.
// Keep the original member and index its filesystem under a separate name.
static int tar_octal(const byte *p,unsigned n,u64 *value) {
    unsigned i=0;
    while (i<n && p[i]==' ') i++;
    if (i==n || p[i]<'0' || p[i]>'7') return 0;
    *value=0;
    while (i<n && p[i]>='0' && p[i]<='7') *value=*value*8+p[i++]-'0';
    while (i<n && (p[i]==' ' || !p[i])) i++;
    return i==n;
}

static int image_tar(Archive *a) {
    byte h[512];
    u64 pos=0;
    if (a->probe && a->length>1024*1024) return 0;
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    unsigned images=0;
    for (unsigned index=0;index<100000;index++) {
        if (!read_at(a,pos,h,sizeof h)) return BAD;
        if (!h[0]) {
            for (unsigned j=0;j<512;j++) if (h[j]) return BAD;
            return images?0:UNKNOWN;
        }
        u64 stored,size,sum=0;
        for (unsigned j=0;j<512;j++) sum+=j>=148 && j<156?32:h[j];
        if (memcmp(h+257,"ustar",5) || !tar_octal(h+148,8,&stored) || sum!=stored ||
            !tar_octal(h+124,12,&size)) return BAD;
        pos+=512;
        if (!range_ok(d,pos,size)) return BAD;
        if (!h[156] || h[156]=='0' || h[156]=='5') {
            char raw[257]={0};
            unsigned len=0;
            if (!h[262] && h[345]) {
                while (len<155 && h[345+len]) { raw[len]=(char)h[345+len]; len++; }
                raw[len++]='/';
            }
            memcpy(raw+len,h,100);
            const char *leaf=raw;
            while (leaf[0]=='.' && leaf[1]=='/') leaf+=2;
            wchar_t name[270];
            if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,leaf,-1,name,260)) return BAD;
            if (h[156]=='5') {
                if (*name && wcscmp(name,L".") && !tree_path(d,name,1)) return BAD;
            } else {
                if (compressed_file(d,name,pos,size,size,0,0,0)) return BAD;
                const wchar_t *suffix=wcsrchr(name,L'.');
                if (suffix && !_wcsicmp(suffix,L".img")) {
                    images++;
                    byte magic[2];
                    if (size>=2048 && read_at(a,pos+1080,magic,2) && le(magic,2)==0xef53) {
                        wcscat(name,L".files");
                        DiscFile *folder=tree_path(d,name,1);
                        if (!folder) return BAD;
                        int err=ext_index(a,pos,size,folder->path);
                        if (err) return err;
                    }
                }
            }
        } else if (h[156]!='1' && h[156]!='2') return UNSUPPORTED;
        pos+=(size+511)&~511ULL;
    }
    return BAD;
}

static int wrapped_img(Archive *a,int gzip) {
    if (gzip) {
        if (a->probe && large_gzip(a) && !gzip_probe(a,0)) return 0;
        size_t used=0;
        int err=gzip_buffer(a,0,&a->image,&used,0);
        if (err) return err;
        a->length=used;
    }
    byte magic[5];
    if (read_at(a,257,magic,5) && !memcmp(magic,"ustar",5)) return image_tar(a);
    int err=image_fs(a);
    if (err!=UNKNOWN || a->disc) return err;
    return disc_open(a);
}
