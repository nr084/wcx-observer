// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// PDF attachment reader. Only file specifications backed by local /EF
// streams are exported. No actions, remote paths or page content are run.
typedef struct { const byte *p; size_t n; } PdfTok;
typedef struct { const byte *p,*end; } PdfCursor;
typedef struct { u64 key; const byte *p; size_t n; int filter; } PdfStream;
typedef struct { u64 key; wchar_t name[256]; } PdfRef;
typedef struct {
    PdfStream *streams;
    PdfRef *refs;
    unsigned count,files;
    size_t expanded;
    int probe;
    unsigned scan_depth;
} Pdf;

static int pdf_space(byte c) {
    return !c || c==9 || c==10 || c==12 || c==13 || c==32;
}
static PdfTok pdf_token(PdfCursor *c) {
    const byte *p=c->p,*end=c->end;
    while (p<end) {
        if (pdf_space(*p)) { p++; continue; }
        if (*p!='%') break;
        while (p<end && *p!=10 && *p!=13) p++;
    }
    const byte *start=p;
    if (p<end) {
        byte first=*p++;
        if ((first=='<' || first=='>') && p<end && *p==first) p++;
        else if (first=='<') {
            while (p<end && *p!='>') p++;
            if (p<end) p++;
        } else if (first=='(') {
            unsigned level=1;
            while (p<end && level) {
                byte b=*p++;
                if (b=='\\' && p<end) p++;
                else if (b=='(') level++;
                else if (b==')') level--;
            }
        } else if (!strchr("[]>)",first)) {
            while (p<end && !pdf_space(*p) && !strchr("()<>[]/%",*p)) p++;
        }
    }
    c->p=p;
    return (PdfTok){start,(size_t)(p-start)};
}
static int pdf_is(PdfTok t,const char *s) {
    return t.n==strlen(s) && !memcmp(t.p,s,t.n);
}
static unsigned pdf_uint(PdfTok t) {
    unsigned v=0;
    if (!t.n || t.n>9) return UINT_MAX;
    for (size_t i=0;i<t.n;i++) {
        if (t.p[i]<'0' || t.p[i]>'9') return UINT_MAX;
        v=v*10+t.p[i]-'0';
    }
    return v;
}
static u64 pdf_key(PdfTok id,PdfTok gen) {
    unsigned a=pdf_uint(id),b=pdf_uint(gen);
    return a && a!=UINT_MAX && b<=65535?((u64)a<<16)|b:0;
}
static int pdf_hex(byte c) {
    if (c>='0' && c<='9') return c-'0';
    if (c>='a' && c<='f') return c-'a'+10;
    if (c>='A' && c<='F') return c-'A'+10;
    return -1;
}
static int pdf_filename(PdfTok t,wchar_t *result) {
    if (t.n<2 || t.n>4096 || (t.p[0]!='(' && t.p[0]!='<')) return 0;
    byte raw[1024];
    unsigned n=0;
    int high=-1;
    for (size_t i=1;i<t.n-1;i++) {
        byte b=t.p[i];
        if (n>=sizeof raw-1) return 0;
        if (*t.p=='<') {
            if (pdf_space(b)) continue;
            int digit=pdf_hex(b);
            if (digit<0) return 0;
            if (high<0) { high=digit; continue; }
            b=(byte)(16*high+digit); high=-1;
        } else if (b=='\\') {
            if (++i>=t.n-1) return 0;
            b=t.p[i];
            if (b>='0' && b<='7') {
                b-='0';
                for (int j=0;j<2 && i+1<t.n-1 && t.p[i+1]>='0' && t.p[i+1]<='7';j++)
                    b=(byte)(8*b+t.p[++i]-'0');
            } else if (b==13 || b==10) {
                if (b==13 && i+1<t.n-1 && t.p[i+1]==10) i++;
                continue;
            } else if (b && strchr("nrtbf",b)) return 0;
        }
        raw[n++]=b;
    }
    if (high>=0) raw[n++]=(byte)(high*16);
    wchar_t s[1025];
    int chars=0;
    if (n>=2 && raw[0]==254 && raw[1]==255) {
        if (n%2) return 0;
        for (unsigned i=2;i<n;i+=2) s[chars++]=(wchar_t)(raw[i]*256+raw[i+1]);
    } else {
        unsigned skip=n>=3 && !memcmp(raw,"\xef\xbb\xbf",3)?3:0;
        chars=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(char*)raw+skip,n-skip,s,1024);
        if (!chars) chars=MultiByteToWideChar(1252,0,(char*)raw,n,s,1024);
    }
    s[chars]=0;
    if (!chars || wcslen(s)!=(size_t)chars) return 0;
    const wchar_t *leaf=s;
    for (int i=0;i<chars;i++) if (s[i]=='/' || s[i]=='\\') leaf=s+i+1;
    if (!component_ok(leaf)) return 0;
    wcscpy(result,leaf);
    return 1;
}

// Decode Flate streams with per-object and document-wide output limits.
static int pdf_unpack(Pdf *pdf,const PdfStream *s,Buffer *out) {
    if (!s->filter) return s->n && s->n<=128u*1024*1024 && !blast_output(out,(byte*)s->p,(unsigned)s->n);
    if (s->filter!=1) return 0;
    z_stream z={0};
    if (inflateInit(&z)!=Z_OK) return 0;
    z.next_in=(byte*)s->p; z.avail_in=(unsigned)s->n;
    int rc;
    do {
        byte buf[32768];
        z.next_out=buf; z.avail_out=sizeof buf;
        rc=inflate(&z,Z_NO_FLUSH);
        unsigned n=sizeof buf-z.avail_out;
        size_t limit=pdf->probe?8u*1024*1024:256u*1024*1024;
        if ((pdf->expanded+=n)>limit || (n && blast_output(out,buf,n))) { rc=Z_DATA_ERROR; break; }
    } while (rc==Z_OK);
    inflateEnd(&z);
    return rc==Z_STREAM_END;
}

typedef struct {
    PdfTok name,unicode;
    u64 ref;
    unsigned length,first;
    int filter,objects,ef;
} PdfDict;

static int pdf_dict(Pdf *pdf,PdfCursor *c,PdfDict *d,unsigned depth) {
    if (depth>48) return BAD;
    d->length=UINT_MAX;
    for (;;) {
        PdfTok k=pdf_token(c);
        if (!k.n) return BAD;
        if (pdf_is(k,">>")) break;
        if (pdf_is(k,"<<")) {
            PdfDict nested={0};
            int err=pdf_dict(pdf,c,&nested,depth+1);
            if (err) return err;
            continue;
        }
        if (*k.p!='/') continue;
        if (pdf_is(k,"/Encrypt")) return UNSUPPORTED;
        PdfCursor look=*c;
        PdfTok v=pdf_token(&look);
        if (pdf_is(k,"/EF") && pdf_is(v,"<<")) {
            PdfDict child={.ef=1};
            *c=look;
            int err=pdf_dict(pdf,c,&child,depth+1);
            if (err) return err;
            d->ref=child.ref;
        } else if (pdf_is(k,"/F") || pdf_is(k,"/UF")) {
            if (d->ef) {
                PdfTok gen=pdf_token(&look);
                u64 key=pdf_key(v,gen);
                if (key && pdf_is(pdf_token(&look),"R") && (!d->ref || pdf_is(k,"/UF"))) d->ref=key;
            } else if (pdf_is(k,"/UF")) d->unicode=v;
            else d->name=v;
        } else if (pdf_is(k,"/Length")) {
            d->length=pdf_uint(v);
            if (pdf_uint(pdf_token(&look))!=UINT_MAX) d->length=UINT_MAX;
        } else if (pdf_is(k,"/Filter")) {
            int array=pdf_is(v,"[");
            if (array) v=pdf_token(&look);
            d->filter=(pdf_is(v,"/FlateDecode") || pdf_is(v,"/Fl")) &&
                (!array || pdf_is(pdf_token(&look),"]"))?1:2;
        } else if (pdf_is(k,"/Type")) d->objects=pdf_is(v,"/ObjStm");
        else if (pdf_is(k,"/First")) d->first=pdf_uint(v);
    }
    if (!d->ef && d->ref) {
        if (pdf->files>=8192) return BAD;
        PdfRef *r=pdf->refs+pdf->files++;
        r->key=d->ref;
        if (!pdf_filename(d->unicode,r->name) && !pdf_filename(d->name,r->name))
            swprintf(r->name,256,L"attachment-%u.bin",pdf->files);
    }
    return 0;
}

static int pdf_scan(Pdf *pdf,PdfCursor c,int inner) {
    PdfTok prev={0},last={0};
    u64 key=0;
    while (c.p<c.end) {
        PdfTok t=pdf_token(&c);
        if (!t.n) break;
        if (pdf_is(t,"obj")) key=pdf_key(prev,last);
        if (pdf_is(t,"endobj")) key=0;
        prev=last; last=t;
        if (!pdf_is(t,"<<")) continue;
        PdfDict d={0};
        int err=pdf_dict(pdf,&c,&d,0);
        if (err) return err;
        if (inner || !key) continue;
        PdfCursor look=c;
        if (!pdf_is(pdf_token(&look),"stream")) continue;
        const byte *p=look.p;
        while (p<c.end && (*p==' ' || *p=='\t')) p++;
        if (p==c.end || (*p!=13 && *p!=10)) return BAD;
        if (*p++==13 && p<c.end && *p==10) p++;
        if (d.length==UINT_MAX) {
            const byte *q=p;
            while (c.end-q>=9 && memcmp(q,"endstream",9)) q++;
            if (c.end-q<9) return BAD;
            c.p=q+9;
            if (q>p && q[-1]==10) q--;
            if (q>p && q[-1]==13) q--;
            d.length=(unsigned)(q-p);
        } else {
            if ((size_t)(c.end-p)<d.length) return BAD;
            c.p=p+d.length;
            if (!pdf_is(pdf_token(&c),"endstream")) return BAD;
        }
        PdfStream s={key,p,d.length,d.filter};
        if (d.objects) {
            Buffer b={0};
            if (pdf->scan_depth>=16) err=BAD;
            else if (pdf_unpack(pdf,&s,&b) && d.first<b.len) {
                pdf->scan_depth++;
                err=pdf_scan(pdf,(PdfCursor){b.buf+d.first,b.buf+b.len},1);
                pdf->scan_depth--;
            }
            free(b.buf);
            if (err) return err;
        } else {
            if (pdf->count>=65536) return BAD;
            pdf->streams[pdf->count++]=s;
        }
    }
    return 0;
}

static int pdf_compare(const void *x,const void *y) {
    const PdfStream *a=x,*b=y;
    return (a->key>b->key)-(a->key<b->key);
}
static int pdf_probe(Archive *a) {
    // Recognition must not allocate or download the whole document. Embedded
    // files are announced by these names in the object dictionaries. Scan a
    // bounded prefix and suffix, which keeps Ctrl+PgDn predictable on shares.
    static const char *tags[]={"/EmbeddedFile","/Filespec","/EF"};
    const u64 step=65536, budget=1024*1024;
    u64 spans[2][2]={{0,a->length<budget?a->length:budget},
                     {a->length>budget?a->length-budget:0,a->length}};
    byte buf[65536];
    for (unsigned span=0;span<2;span++) {
        for (u64 pos=spans[span][0];pos<spans[span][1];) {
            size_t n=(size_t)((spans[span][1]-pos)>step?step:spans[span][1]-pos);
            if (!n || !read_at(a,pos,buf,n)) return UNKNOWN;
            for (size_t i=0;i<n;i++) for (unsigned t=0;t<sizeof tags/sizeof *tags;t++) {
                size_t len=strlen(tags[t]);
                if (i+len<=n && !memcmp(buf+i,tags[t],len)) return 0;
            }
            pos+=n;
        }
    }
    return UNKNOWN;
}
static int pdf_open(Archive *a) {
    // Small documents are parsed during probe so compressed object streams
    // follow the same recognition path as a real open. Large documents use
    // the bounded signature scan above to avoid pulling the whole file.
    if (a->probe && a->length>1024u*1024u) return pdf_probe(a);
    if (a->length>128u*1024*1024) return UNSUPPORTED;
    byte *data=malloc((size_t)a->length);
    Pdf pdf={.streams=calloc(65536,sizeof(PdfStream)),.refs=calloc(8192,sizeof(PdfRef)),.probe=a->probe};
    int err=MEMORY;
    Disc *d=new_tree(a);
    if (!data || !pdf.streams || !pdf.refs || !d) goto done;
    if (!read_at(a,0,data,(size_t)a->length)) { err=READ_ERR; goto done; }
    err=pdf_scan(&pdf,(PdfCursor){data,data+a->length},0);
    if (err) goto done;
    qsort(pdf.streams,pdf.count,sizeof(PdfStream),pdf_compare);
    err=UNKNOWN;
    for (unsigned i=0;i<pdf.files;i++) {
        PdfRef *r=pdf.refs+i;
        PdfStream query={.key=r->key};
        PdfStream *s=bsearch(&query,pdf.streams,pdf.count,sizeof query,pdf_compare);
        if (!s || !s->p || s->filter>1) continue;
        // Small streams are checked so malformed PDFs are rejected in the
        // same way as a normal open. The probe limit in pdf_unpack bounds any
        // compressed expansion. Large streams only need their reference.
        if (a->probe && (!s->filter || s->n>1048576)) { err=0; break; }
        if (!s->filter) {
            if (compressed_file(d,r->name,(u64)(s->p-data),s->n,s->n,0,0,0)) { err=BAD; break; }
        } else {
            Buffer b={0};
            if (!pdf_unpack(&pdf,s,&b)) { free(b.buf); err=BAD; break; }
            DiscFile *f=tree_path(d,r->name,0);
            if (!f) { free(b.buf); err=BAD; break; }
            f->data=b.buf; f->size=b.len; f->stored=s->n;
            d->memory+=b.len;
        }
        if (a->probe) { err=0; break; }
        s->p=NULL;
        err=0;
    }
done:
    free(data); free(pdf.streams); free(pdf.refs);
    return err;
}
