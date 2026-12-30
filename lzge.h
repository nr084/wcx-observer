// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// GEA stores numbers least-significant bit first in a high-bit-first stream.
typedef struct { const byte *src; size_t bit,bits; int failed; } GeBits;
typedef struct { unsigned child[2400][2],root,n; } GeTree;
static unsigned ge_bits(GeBits *s,unsigned n) {
    if (s->failed || n>24 || n>s->bits-s->bit) { s->failed=1; return 0; }
    unsigned v=0;
    for (unsigned i=0;i<n;i++) {
        size_t k=s->bit++;
        v|=((s->src[k/8]>>(7-(k%8)))&1u)<<i;
    }
    return v;
}

static unsigned ge_symbol(GeBits *s,const GeTree *t) {
    unsigned node=t->root;
    while (node>=t->n && !s->failed) {
        node=t->child[node][ge_bits(s,1)];
        if (node==UINT_MAX) s->failed=1;
    }
    return s->failed?0:node;
}

// Leaves precede internal nodes of equal weight. Pair in FIFO order.
static int ge_tree(GeBits *s,GeTree *tree,unsigned n,byte *previous) {
    unsigned width=1+ge_bits(s,n==20?2:3),minlen=ge_bits(s,width);
    unsigned maxlen=minlen+ge_bits(s,width);
    if (!minlen || maxlen>64 || n>1200) return 0;
    GeTree *pre=NULL;
    if (n!=20) {
        pre=malloc(sizeof *pre);
        if (!pre || !ge_tree(s,pre,20,NULL)) { free(pre); return 0; }
    }
    unsigned lengths[2400]={0},waiting[65]={0},repeat=0;
    for (unsigned i=0;i<n && !s->failed;i++) {
        unsigned code;
        if (repeat) { --repeat; code=0; }
        else if (!pre) code=ge_bits(s,width);
        else {
            code=ge_symbol(s,pre);
            if (code==19) code=ge_bits(s,width);
            else if (code>=16) {
                unsigned run=code==16?4+ge_bits(s,2):code==17?8+ge_bits(s,4):24+ge_bits(s,6);
                if (run>n-i) s->failed=1;
                repeat=run-1; code=0;
            }
        }
        if (previous) {
            if (code<16) code=(code+previous[i])%16;
            previous[i]=code<16?(byte)code:0;
        }
        lengths[i]=code?code+minlen-1:0;
        if (lengths[i]>maxlen) s->failed=1;
    }
    free(pre);
    if (s->failed) return 0;
    tree->n=n;
    unsigned nodes=n;
    for (unsigned i=0;i<nodes;i++) {
        unsigned k=lengths[i];
        if (!k) continue;
        if (!waiting[k]) { waiting[k]=i+1; continue; }
        if (nodes>=2400) return 0;
        tree->child[nodes][0]=waiting[k]-1;
        tree->child[nodes][1]=i;
        waiting[k]=0;
        lengths[nodes++]=k-1;
        if (k==1) { tree->root=nodes-1; return 1; }
    }
    if (!waiting[1] || nodes>=2400) return 0;
    tree->root=nodes;
    tree->child[nodes][0]=waiting[1]-1;
    tree->child[nodes][1]=UINT_MAX;
    return 1;
}

static int lzge(const byte *src,size_t bytes,byte *dst,unsigned size) {
    if (bytes>SIZE_MAX/8) return 0;
    GeBits bits={src,0,bytes*8,0};
    GeTree tree;
    byte previous[1200]={0};
    unsigned width=1;
    while (width<21 && (1u<<width)<=size) width++;
    unsigned offsets[50]={0},extra[50]={0},slots=3,base=2;
    do {
        unsigned k=slots++;
        extra[k]=k<5?1:k<8?2:k>=36?17:k/2-1;
        offsets[k]=base;
        base+=1u<<extra[k];
    } while (slots<50 && base<(1u<<width));
    unsigned recent[]={3,4,5};
    for (unsigned pos=0,token=0;pos<size;token++) {
        if (token%10000==0 && !ge_tree(&bits,&tree,257+18*slots,previous)) return 0;
        unsigned v=ge_symbol(&bits,&tree);
        if (bits.failed) return 0;
        if (v<256) { dst[pos++]=(byte)v; continue; }
        v-=256;
        unsigned slot=v/18,l=slot==slots?18:v%18,len=2,dist;
        for (unsigned i=0;i<l;i++) len+=1u<<(i<6?0:i/2-2);
        len+=ge_bits(&bits,l==18?width:l<6?0:l/2-2);
        if (l==18) dist=ge_bits(&bits,width);
        else {
            dist=slot<3?recent[slot]:offsets[slot]+ge_bits(&bits,extra[slot]);
            if (slot>=2) recent[2]=recent[1];
            if (slot) { recent[1]=recent[0]; recent[0]=dist; }
        }
        if (!dist || dist>pos || len>size-pos || bits.failed) return 0;
        while (len--) { dst[pos]=dst[pos-dist]; pos++; }
    }
    return 1;
}
