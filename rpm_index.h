// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// Build large RPM listings from the signed header's file metadata. This
// does not verify a package signature. The CPIO is checked on first use.
static int rpm_list(Archive *a,int gzip) {
    RpmField *t=a->rpm;
    unsigned count=t[0].count,dirs=t[4].count;
    if (!count || count>50000 || !dirs || dirs>count ||
        t[1].count!=count || t[2].count!=count || t[3].count!=count) return BAD;
    byte *data[7]={0};
    char **names=calloc(dirs,sizeof *names);
    if (!names) return MEMORY;
    int err=BAD;
    size_t total=0;
    for (unsigned i=0;i<7;i++) {
        if (i>=5 && t[i].count!=count) continue;
        size_t length=t[i].bytes;
        if (i==3 || i==4) {
            for (unsigned j=0;j<7;j++)
                if (t[j].pos>t[i].pos && t[j].pos-t[i].pos<length) length=(size_t)(t[j].pos-t[i].pos);
        } else {
            size_t need=count*(i==1?2:4);
            if (need>length) goto done;
            length=need;
        }
        if (!length || length>16u*1024*1024-total) goto done;
        total+=length;
        t[i].bytes=(unsigned)length;
        data[i]=malloc(length);
        if (!data[i] || !read_at(a,t[i].pos,data[i],length)) goto done;
    }
    byte *p=data[4],*end=p+t[4].bytes;
    for (unsigned i=0;i<dirs;i++) {
        names[i]=(char*)p;
        byte *nul=memchr(p,0,(size_t)(end-p));
        if (!nul || nul-p>4095) goto done;
        p=nul+1;
    }
    Disc *d=new_tree(a);
    if (!d) goto done;
    if (a->used && !memory_file(d,L"info.txt",a->info,a->used)) goto done;
    if (compressed_file(d,gzip?L"payload.cpio.gz":L"payload.cpio",a->next,
                        a->length-a->next,a->length-a->next,0,0,0)) goto done;
    unsigned initial=d->count;
    a->rpm_limit=16ULL*1024*1024+(u64)count*8192;
    p=data[3]; end=p+t[3].bytes;
    for (unsigned i=0;i<count;i++) {
        byte *nul=memchr(p,0,(size_t)(end-p));
        if (!nul || nul-p>1023) goto done;
        const char *leaf=(char*)p;
        p=nul+1;
        unsigned mode=data[1][2*i]&0xf0;
        if (mode!=0x80 && mode!=0x40) continue;
        if (data[6] && (be(data[6]+4*i)&64)) continue; // RPMFILE_GHOST
        unsigned id=be(data[2]+4*i);
        if (id>=dirs || !*leaf || strpbrk(leaf,"/\\")) goto done;
        const char *folder=names[id];
        if (*folder=='/') folder++;
        if (folder[0]=='.' && folder[1]=='/') folder+=2;
        wchar_t path[1024]=L"payload\\";
        int k=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,folder,-1,path+8,1016);
        if (!k || !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,leaf,-1,path+7+k,1017-k)) goto done;
        DiscFile *f=tree_path(d,path,mode==0x40);
        if (!f) goto done;
        if (data[5]) f->stamp=be(data[5]+4*i);
        if (!f->dir) {
            f->size=be(data[0]+4*i);
            a->rpm_limit+=f->size;
            if (a->rpm_limit>16ULL*1024*1024*1024) goto done;
            f->deferred=1;
        }
    }
    if (d->count>initial) { a->rpm_gzip=gzip; err=0; }
done:
    for (unsigned i=0;i<7;i++) free(data[i]);
    free(names);
    return err;
}
