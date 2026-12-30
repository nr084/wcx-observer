// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include <blast.h>
#undef local
typedef struct { byte *buf; unsigned len,cap; } Buffer;
static unsigned empty_input(void *ctx,byte **p) { (void)ctx; (void)p; return 0; }
static int blast_output(void *ctx,byte *p,unsigned n) {
    Buffer *b=ctx;
    if (n>128*1024*1024-b->len) return 1;
    if (b->len+n>b->cap) {
        b->cap=2*(b->len+n);
        byte *q=realloc(b->buf,b->cap);
        if (!q) return 1;
        b->buf=q;
    }
    memcpy(b->buf+b->len,p,n);
    b->len+=n;
    return 0;
}
static SRWLOCK blast_lock=SRWLOCK_INIT;
static int explode_dcl(byte *p,unsigned n,Buffer *b) {
    AcquireSRWLockExclusive(&blast_lock);
    int rc=blast(empty_input,NULL,blast_output,b,&n,&p);
    ReleaseSRWLockExclusive(&blast_lock);
    return rc==0;
}
