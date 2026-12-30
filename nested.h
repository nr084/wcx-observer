// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
static void nested_cab(Archive *a,unsigned index) {
    Disc *outer=a->disc;
    DiscFile *member=outer->files+index;
    const wchar_t *prefix=member->path;
    if (member->size<36 || member->size>128u*1024*1024 ||
        member->stored>128u*1024*1024 || wcslen(prefix)>980) return;
    if (member->pieces!=1 && !member->data) return;
    Archive *sub=calloc(1,sizeof *sub);
    if (!sub) return;
    sub->length=member->size;
    sub->path=member->path;
    sub->image=malloc((size_t)member->size);
    if (!sub->image) goto done;
    if (member->codec) {
        byte *src=malloc((size_t)member->stored);
        if (!src) goto done;
        z_stream z={0};
        int ok=0;
        if (read_at(a,outer->ext[member->first].pos,src,(size_t)member->stored) &&
            inflateInit2(&z,member->codec==8?-15:15)==Z_OK) {
            z.next_in=src; z.avail_in=(unsigned)member->stored;
            z.next_out=sub->image; z.avail_out=(unsigned)sub->length;
            ok=inflate(&z,Z_FINISH)==Z_STREAM_END && !z.avail_in && !z.avail_out;
            inflateEnd(&z);
        }
        free(src);
        if (!ok) goto done;
    } else if (member->data) memcpy(sub->image,member->data,(size_t)sub->length);
    else if (!read_at(a,outer->ext[member->first].pos,sub->image,(size_t)sub->length)) goto done;
    if (member->ai_header) for (unsigned j=0;j<512;j++) sub->image[j]^=255;
    if (member->verify && crc32(0,sub->image,(unsigned)sub->length)!=member->crc) goto done;
    Disc *inner=new_tree(sub);
    if (!inner) goto done;
    cabinet(inner,sub->image,(size_t)sub->length,1);
    for (unsigned i=0;i<inner->count;i++) {
        DiscFile *f=inner->files+i;
        if (f->dir || outer->memory+f->size>256ULL*1024*1024) continue;
        const wchar_t *rel=f->path;
        if (!wcsncmp(rel,L"Cabinet-1\\",10)) rel+=10;
        if (wcslen(prefix)+wcslen(rel)+8>=1024) continue;
        wchar_t target[1024];
        swprintf(target,1024,L"%ls.files\\%ls",prefix,rel);
        if (f->data) {
            DiscFile *dst=tree_path(outer,target,0);
            if (!dst) break;
            dst->data=f->data; f->data=NULL;
            dst->size=f->size;
            outer->memory+=f->size;
        } else if (f->pieces==1 && !f->codec) {
            Extent x=inner->ext[f->first];
            if (range_ok(inner,x.pos,f->size) &&
                !memory_file(outer,target,sub->image+x.pos,(size_t)f->size)) break;
        }
    }
done:
    disc_close(sub->disc);
    free(sub->image);
    free(sub);
}

static int expand_packages(Archive *a) {
    byte magic[2];
    if (!a->disc || a->probe || !read_at(a,0,magic,2) || memcmp(magic,"MZ",2)) return 0;
    unsigned count=a->disc->count,opened=0;
    u64 remaining=512ULL*1024*1024;
    for (unsigned i=0;i<count && opened<16;i++) {
        DiscFile *f=a->disc->files+i;
        const wchar_t *dot=wcsrchr(f->path,L'.');
        if (!dot || f->dir || f->size>remaining) continue;
        if (!_wcsicmp(dot,L".cab")) {
            // embedded_cab already exposes the root setup.cab as Cabinet-1.
            if (!_wcsicmp(f->path,L"setup.cab") && count>1 &&
                !wcsncmp(a->disc->files[1].path,L"Cabinet-",8)) continue;
            opened++; remaining-=f->size;
            nested_cab(a,i);
            continue;
        }
    }
    return 0;
}
