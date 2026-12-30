// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include <ctype.h>
static const byte *line_end(const byte *p,const byte *end) {
    const byte *q=memchr(p,'\n',(size_t)(end-p));
    return q?q+1:end;
}

static void field(const byte *p,const byte *end,const char *key,char *dst,size_t cap) {
    size_t k=strlen(key),n=0;
    int found=0;
    while (p<end) {
        const byte *next=line_end(p,end),*last=next;
        while (last>p && (last[-1]=='\r' || last[-1]=='\n')) --last;
        if (p==last) break;
        if (found && *p!=' ' && *p!='\t') break;
        if (!found && (size_t)(last-p)>k && p[k]==':' && !_strnicmp((const char*)p,key,k)) {
            p+=k+1;
            found=1;
        }
        if (found) {
            while (p<last && (*p==' ' || *p=='\t')) p++;
            if (n && n+1<cap) dst[n++]=' ';
            while (p<last && n+1<cap) dst[n++]=(char)*p++;
        }
        p=next;
    }
    dst[n]=0;
}

static int hexbyte(const char *p) {
    unsigned char a=p[0],b=p[1];
    if (!isxdigit(a) || !isxdigit(b)) return -1;
    return (isdigit(a)?a-'0':tolower(a)-'a'+10)*16+(isdigit(b)?b-'0':tolower(b)-'a'+10);
}

static int parameter(const char *s,const char *key,char *out,size_t cap) {
    size_t n=strlen(key);
    while ((s=strchr(s,';'))) {
        s++; s+=strspn(s," \t");
        if (_strnicmp(s,key,n)) continue;
        s+=n;
        int encoded=*s=='*';
        s+=encoded;
        if (*s!='=') continue;
        s++;
        if (encoded) {
            const char *q=strstr(s,"''");
            if (q) s=q+2;
        }
        int quote=*s=='"';
        s+=quote;
        size_t j=0;
        while (*s && *s!=(quote?'"':';') && j+1<cap) {
            if (encoded && *s=='%' && s[1] && s[2] && hexbyte(s+1)>0) {
                out[j++]=(char)hexbyte(s+1); s+=3;
            } else out[j++]=*s++;
        }
        out[j]=0;
        return j!=0;
    }
    return 0;
}

static size_t decode_mail(byte *p,size_t n,const char *enc) {
    size_t out=0;
    if (!_stricmp(enc,"base64")) {
        const char *alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        unsigned bits=0,v=0;
        for (size_t i=0;i<n;i++) {
            if (p[i]=='=') break;
            if (isspace(p[i])) continue;
            const char *q=strchr(alphabet,p[i]);
            if (!q || !p[i]) return SIZE_MAX;
            v=(v<<6)|(unsigned)(q-alphabet); bits+=6;
            if (bits>=8) { bits-=8; p[out++]=(byte)(v>>bits); }
        }
        return out;
    }
    if (_stricmp(enc,"quoted-printable")) return n;
    for (size_t i=0;i<n;i++) {
        if (p[i]=='=' && i+1<n) {
            if (p[i+1]=='\n') { i++; continue; }
            if (i+2<n && p[i+1]=='\r' && p[i+2]=='\n') { i+=2; continue; }
            if (i+2<n && hexbyte((char*)p+i+1)>=0) {
                p[out++]=(byte)hexbyte((char*)p+i+1); i+=2; continue;
            }
        }
        p[out++]=p[i];
    }
    return out;
}

static int mime_part(Disc *d,byte *p,byte *end,unsigned depth) {
    if (depth>24 || d->count>50000) return BAD;
    byte *body=p;
    while (body<end) {
        byte *q=(byte*)line_end(body,end);
        int blank=(*body=='\n' || (*body=='\r' && q-body==2));
        body=q;
        if (blank) break;
        if (body-p>262144) return BAD;
    }
    char type[2048],disp[2048],enc[128],name[1024]={0};
    field(p,body,"Content-Type",type,sizeof type);
    field(p,body,"Content-Disposition",disp,sizeof disp);
    field(p,body,"Content-Transfer-Encoding",enc,sizeof enc);
    if (!depth) {
        char from[64];
        field(p,body,"From",from,sizeof from);
        if (!*from && !*type) return UNKNOWN;
        if (d->a->probe && d->a->length>1048576) return 0;
        if (!memory_file(d,L"headers.txt",p,body-p)) return MEMORY;
    }
    if (!_strnicmp(type,"multipart/",10)) {
        char boundary[256];
        if (!parameter(type,"boundary",boundary,sizeof boundary)) return BAD;
        size_t n=strlen(boundary);
        byte *start=NULL;
        while (body<end) {
            byte *q=(byte*)line_end(body,end);
            if ((size_t)(q-body)>=n+2 && !memcmp(body,"--",2) && !memcmp(body+2,boundary,n) &&
                ((size_t)(q-body)==n+2 || strchr("- \r\n\t",body[n+2]))) {
                if (start) {
                    byte *stop=body;
                    if (stop>start && stop[-1]=='\n') --stop;
                    if (stop>start && stop[-1]=='\r') --stop;
                    int err=mime_part(d,start,stop,depth+1);
                    if (err) return err;
                }
                if ((size_t)(q-body)>=n+4 && !memcmp(body+n+2,"--",2)) return start?0:BAD;
                start=q;
            }
            body=q;
        }
        return BAD;
    }
    if (!parameter(disp,"filename",name,sizeof name) && !parameter(type,"name",name,sizeof name)) {
        char location[1024];
        field(p,body,"Content-Location",location,sizeof location);
        char *base=strrchr(location,'/');
        if (base) strcpy(name,base+1);
    }
    wchar_t file[256]={0};
    if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,file,256) || !component_ok(file)) {
        const wchar_t *suffix=!_strnicmp(type,"text/html",9)?L"html":
            !_strnicmp(type,"message/rfc822",14)?L"eml":
            !*type || !_strnicmp(type,"text/",5)?L"txt":L"bin";
        swprintf(file,256,L"part-%04u.%ls",d->count,suffix);
    }
    size_t size=decode_mail(body,end-body,enc);
    if (size==SIZE_MAX) return BAD;
    return memory_file(d,file,body,size)?0:MEMORY;
}

static int mail_open(Archive *a,int kind) {
    Disc *d=new_tree(a);
    if (!d) return MEMORY;
    if (kind==2) {
        byte h[48];
        if (!read_at(a,0,h,6) || memcmp(h,"\x20\x06\x79\x19",4)) return BAD;
        u64 p=le(h+4,2);
        while (p<a->length) {
            if (!read_at(a,p,h,48) || memcmp(h,"\x21\x09\x70\x19",4) || le(h+4,4)!=48) return BAD;
            unsigned n=le(h+36,4);
            wchar_t name[48];
            swprintf(name,48,L"message-%06u.eml",d->count+1);
            DiscFile *f=add_file(d,L"",name,0,1);
            if (!f || add_piece(d,f,p+48,n)) return BAD;
            if (a->probe) return 0;
            f->stamp=le(h+12,4);
            p+=48+n;
        }
        return d->count?0:BAD;
    }
    if (kind==1) {
        if (a->probe) return 0;
        if (_fseeki64(a->file,0,SEEK_SET)) return READ_ERR;
        char line[8192];
        u64 last=0;
        int bol=1;
        while (fgets(line,sizeof line,a->file)) {
            if (bol && !strncmp(line,"From ",5)) {
                u64 pos=_ftelli64(a->file);
                if (last) {
                    wchar_t name[48];
                    swprintf(name,48,L"message-%06u.eml",d->count+1);
                    if (add_piece(d,add_file(d,L"",name,0,1),last,pos-strlen(line)-last)) return BAD;
                }
                last=pos;
            }
            bol=strchr(line,'\n')!=NULL;
        }
        if (!last || ferror(a->file)) return BAD;
        wchar_t name[48];
        swprintf(name,48,L"message-%06u.eml",d->count+1);
        return add_piece(d,add_file(d,L"",name,0,1),last,a->length-last);
    }
    if (a->length>128*1024*1024) return UNSUPPORTED;
    size_t n=a->probe && a->length>1048576?262144:(size_t)a->length;
    byte *buf=malloc(n);
    if (!buf) return MEMORY;
    int err=read_at(a,0,buf,n)?mime_part(d,buf,buf+n,0):BAD;
    free(buf);
    return err;
}
