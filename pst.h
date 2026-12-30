// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// [MS-PST] section 5.1, published mpbbI byte mapping for NDB_CRYPT_PERMUTE.
static const byte pst_permute[256]={
	0x47, 0xf1, 0xb4, 0xe6, 0x0b, 0x6a, 0x72, 0x48, 0x85, 0x4e, 0x9e, 0xeb, 0xe2, 0xf8, 0x94, 0x53,
	0xe0, 0xbb, 0xa0, 0x02, 0xe8, 0x5a, 0x09, 0xab, 0xdb, 0xe3, 0xba, 0xc6, 0x7c, 0xc3, 0x10, 0xdd,
	0x39, 0x05, 0x96, 0x30, 0xf5, 0x37, 0x60, 0x82, 0x8c, 0xc9, 0x13, 0x4a, 0x6b, 0x1d, 0xf3, 0xfb,
	0x8f, 0x26, 0x97, 0xca, 0x91, 0x17, 0x01, 0xc4, 0x32, 0x2d, 0x6e, 0x31, 0x95, 0xff, 0xd9, 0x23,
	0xd1, 0x00, 0x5e, 0x79, 0xdc, 0x44, 0x3b, 0x1a, 0x28, 0xc5, 0x61, 0x57, 0x20, 0x90, 0x3d, 0x83,
	0xb9, 0x43, 0xbe, 0x67, 0xd2, 0x46, 0x42, 0x76, 0xc0, 0x6d, 0x5b, 0x7e, 0xb2, 0x0f, 0x16, 0x29,
	0x3c, 0xa9, 0x03, 0x54, 0x0d, 0xda, 0x5d, 0xdf, 0xf6, 0xb7, 0xc7, 0x62, 0xcd, 0x8d, 0x06, 0xd3,
	0x69, 0x5c, 0x86, 0xd6, 0x14, 0xf7, 0xa5, 0x66, 0x75, 0xac, 0xb1, 0xe9, 0x45, 0x21, 0x70, 0x0c,
	0x87, 0x9f, 0x74, 0xa4, 0x22, 0x4c, 0x6f, 0xbf, 0x1f, 0x56, 0xaa, 0x2e, 0xb3, 0x78, 0x33, 0x50,
	0xb0, 0xa3, 0x92, 0xbc, 0xcf, 0x19, 0x1c, 0xa7, 0x63, 0xcb, 0x1e, 0x4d, 0x3e, 0x4b, 0x1b, 0x9b,
	0x4f, 0xe7, 0xf0, 0xee, 0xad, 0x3a, 0xb5, 0x59, 0x04, 0xea, 0x40, 0x55, 0x25, 0x51, 0xe5, 0x7a,
	0x89, 0x38, 0x68, 0x52, 0x7b, 0xfc, 0x27, 0xae, 0xd7, 0xbd, 0xfa, 0x07, 0xf4, 0xcc, 0x8e, 0x5f,
	0xef, 0x35, 0x9c, 0x84, 0x2b, 0x15, 0xd5, 0x77, 0x34, 0x49, 0xb6, 0x12, 0x0a, 0x7f, 0x71, 0x88,
	0xfd, 0x9d, 0x18, 0x41, 0x7d, 0x93, 0xd8, 0x58, 0x2c, 0xce, 0xfe, 0x24, 0xaf, 0xde, 0xb8, 0x36,
	0xc8, 0xa1, 0x80, 0xa6, 0x99, 0x98, 0xa8, 0x2f, 0x0e, 0x81, 0x65, 0x73, 0xe4, 0xc2, 0xa2, 0x8a,
	0xd4, 0xe1, 0x11, 0xd0, 0x08, 0x8b, 0x2a, 0xf2, 0xed, 0x9a, 0x64, 0x3f, 0xc1, 0x6c, 0xf9, 0xec
};

typedef struct { u64 bid,pos; unsigned len; } PstBlock;
typedef struct {
    Disc *disc;
    PstBlock *blocks;
    unsigned count,cap,word,permute,pages,operations;
} Pst;

static PstBlock *pst_lookup(Pst *p,u64 bid) {
    unsigned l=0,r=p->count;
    bid&=~1ULL;
    while (l<r) {
        unsigned m=(l+r)/2;
        if (p->blocks[m].bid<bid) l=m+1;
        else r=m;
    }
    return l<p->count && p->blocks[l].bid==bid?&p->blocks[l]:NULL;
}

static int pst_read(Pst *p,u64 bid,Buffer *buf,unsigned depth) {
    PstBlock *b=pst_lookup(p,bid);
    if (!b || depth>2 || ++p->operations>2000000) return 0;
    byte data[8192];
    if (b->len>sizeof data || !read_at(p->disc->a,b->pos,data,b->len)) return 0;
    if ((bid&2) && b->len>=8 && data[0]==1) {
        unsigned n=le(data+2,2);
        if (8+n*p->word>b->len) return 0;
        for (unsigned i=0;i<n;i++)
            if (!pst_read(p,le(data+8+i*p->word,p->word),buf,depth+1)) return 0;
        return 1;
    }
    if (!(bid&2) && p->permute)
        for (unsigned i=0;i<b->len;i++) data[i]=pst_permute[data[i]];
    return !blast_output(buf,data,b->len);
}

static u64 subnode(Pst *p,u64 root,unsigned nid,unsigned depth) {
    if (!root || depth>3) return 0;
    Buffer b={0};
    u64 result=0;
    if (pst_read(p,root,&b,0) && b.len>=8 && b.buf[0]==2) {
        unsigned level=b.buf[1],n=le(b.buf+2,2),w=p->word,step=(level?2:3)*w;
        u64 child=0;
        for (unsigned i=0;i<n && w+(i+1)*step<=b.len;i++) {
            byte *r=b.buf+w+i*step;
            if (le(r,4)>nid) break;
            if (le(r,4)==nid || level) child=le(r+w,w);
        }
        result=level?subnode(p,child,nid,depth+1):child;
    }
    free(b.buf);
    return result;
}

static const byte *heap_item(Buffer *b,unsigned id,unsigned *size) {
    unsigned index=(id>>5)&2047;
    // The first allocation page contains the property tree in common PC nodes.
    if (!index || id>>16 || b->len<12 || (id&31)) return NULL;
    unsigned map=le(b->buf,2);
    if (map+6+2*index>b->len || index>le(b->buf+map,2)) return NULL;
    const byte *at=b->buf+map+2+2*index;
    unsigned first=le(at,2),last=le(at+2,2);
    if (last<first || last>map) return NULL;
    *size=last-first;
    return b->buf+first;
}

static int pst_props(Pst *p,Buffer *pc,u64 sub,const wchar_t *dir,unsigned root,unsigned level) {
    unsigned n;
    const byte *items=heap_item(pc,root,&n);
    if (!items || level>5 || ++p->operations>2000000) return BAD;
    for (unsigned j=0;j+(level?6:8)<=n;j+=level?6:8) {
        const byte *it=items+j;
        if (level) {
            if (pst_props(p,pc,sub,dir,le(it+2,4),level-1)) return BAD;
            continue;
        }
        unsigned prop=le(it,2),type=le(it+2,2),id=le(it+4,4);
        const wchar_t *name=NULL;
        switch (prop) {
            case 0x37: name=L"subject.txt"; break;
            case 0xc1a: name=L"sender.txt"; break;
            case 0xe04: name=L"to.txt"; break;
            case 0x7d: name=L"headers.txt"; break;
            case 0x1000: name=L"body.txt"; break;
            case 0x1013: name=L"body.html"; break;
            case 0x1009: name=L"rtf-compressed.bin"; break;
            case 0x3701: name=L"attachment.bin"; break;
            case 0x3707: name=L"filename.txt"; break;
        }
        if (!name || (type!=0x1f && type!=0x1e && type!=0x102)) continue;
        unsigned len=0;
        Buffer b={0};
        const byte *value=NULL;
        if (id&31) {
            u64 bid=subnode(p,sub,id,0);
            if (bid && pst_read(p,bid,&b,0)) { value=b.buf; len=b.len; }
        } else value=heap_item(pc,id,&len);
        if (value && len) {
            wchar_t path[256];
            swprintf(path,256,L"%ls\\%ls",dir,name);
            if (type==0x1f) {
                if (prop==0x37 && len>=4 && le(value,2)==1) { value+=4; len-=4; }
                int bytes=WideCharToMultiByte(CP_UTF8,0,(const wchar_t*)value,len/2,NULL,0,NULL,NULL);
                char *s=bytes?malloc(bytes):NULL;
                if (s) {
                    WideCharToMultiByte(CP_UTF8,0,(const wchar_t*)value,len/2,s,bytes,NULL,NULL);
                    DiscFile *f=memory_file(p->disc,path,s,bytes);
                    free(s);
                    if (!f) { free(b.buf); return MEMORY; }
                }
            } else if (!memory_file(p->disc,path,value,len)) { free(b.buf); return MEMORY; }
        }
        free(b.buf);
    }
    return 0;
}

static int pst_message(Pst *p,const wchar_t *dir,u64 data,u64 sub,int attachment) {
    Buffer b={0};
    if (!pst_read(p,data,&b,0)) { free(b.buf); return BAD; }
    int err=0;
    unsigned before=p->disc->count;
    if (b.len>=12 && b.buf[2]==0xec && b.buf[3]==0xbc) {
        unsigned n;
        const byte *tree=heap_item(&b,le(b.buf+4,4),&n);
        if (tree && n>=8 && tree[0]==0xb5 && tree[1]==2 && tree[2]==6)
            err=pst_props(p,&b,sub,dir,le(tree+4,4),tree[3]);
    }
    if (p->disc->count==before) {
        wchar_t path[256];
        swprintf(path,256,L"%ls\\properties.bin",dir);
        if (!memory_file(p->disc,path,b.buf,b.len)) err=MEMORY;
    }
    free(b.buf);
    if (err==MEMORY || !sub || attachment) return err==MEMORY?err:0;
    Buffer nodes={0};
    if (pst_read(p,sub,&nodes,0) && nodes.len>=8 && nodes.buf[0]==2 && !nodes.buf[1]) {
        unsigned w=p->word,n=le(nodes.buf+2,2);
        for (unsigned i=0;i<n && w+(i+1)*3*w<=nodes.len;i++) {
            byte *r=nodes.buf+w+i*3*w;
            if ((r[0]&31)!=5) continue;
            wchar_t path[192];
            swprintf(path,192,L"%ls\\attachment-%u",dir,i);
            if (pst_message(p,path,le(r+w,w),le(r+2*w,w),1)==MEMORY) { err=MEMORY; break; }
        }
    }
    free(nodes.buf);
    return err==MEMORY?err:0;
}

static int pst_index(Pst *p,u64 pos,unsigned kind,unsigned depth) {
    byte page[512];
    unsigned w=p->word,trailer=w==8?496:500,meta=w==8?488:496;
    if (depth>12 || ++p->pages>100000 || !read_at(p->disc->a,pos,page,sizeof page) ||
        page[trailer]!=kind || page[trailer+1]!=kind) return BAD;
    unsigned count=page[meta],stride=page[meta+2],level=page[meta+3];
    if (stride<(level?3*w:kind==128?2*w+2:4*w) || count*stride>meta) return BAD;
    if (p->disc->a->probe) return 0;
    for (unsigned i=0;i<count;i++) {
        byte *r=page+i*stride;
        if (level) {
            int err=pst_index(p,le(r+2*w,w),kind,depth+1);
            if (err) return err;
        } else if (kind==128) {
            if (p->count==p->cap) {
                if (p->cap>=1048576) return MEMORY;
                unsigned cap=p->cap?p->cap*2:128;
                PstBlock *v=realloc(p->blocks,cap*sizeof *v);
                if (!v) return MEMORY;
                p->blocks=v; p->cap=cap;
            }
            p->blocks[p->count++]=(PstBlock){le(r,w)&~1ULL,le(r+w,w),le(r+2*w,2)};
        } else if ((r[0]&31)==4) {
            wchar_t path[96];
            swprintf(path,96,L"Folder-%08X\\Message-%08X",(unsigned)le(r+3*w,4),(unsigned)le(r,4));
            int err=pst_message(p,path,le(r+w,w),le(r+2*w,w),0);
            if (err) return err;
        }
    }
    return 0;
}
static int pst_open(Archive *a) {
    byte h[564];
    if (!read_at(a,0,h,sizeof h) || memcmp(h+8,"SM",2)) return BAD;
    unsigned v=le(h+10,2),w=v==14 || v==15?4:8;
    if (w==8 && v!=23) return UNSUPPORTED;
    Pst p={.disc=new_tree(a),.word=w,.permute=h[w==8?513:461]};
    if (!p.disc) return MEMORY;
    if (p.permute>1) return UNSUPPORTED;
    int err=pst_index(&p,le(h+(w==8?240:196),w),128,0);
    if (!err) err=pst_index(&p,le(h+(w==8?224:188),w),129,0);
    free(p.blocks);
    return err;
}
