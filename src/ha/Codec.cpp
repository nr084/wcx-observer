// © nr084, 30.12.2026 • GPL-2.0
#include "HAEngine.h"

int HAEngine::getbyte() {
    if (!remaining) {
        if (!packing && ++padding > 32) throw 12;
        return -1;
    }
    int c = getc(input);
    if (c == EOF) throw 18;
    --remaining;
    if (packing) {
        update(c);
        if (++consumed == 32768) { progress(consumed); consumed=0; }
    }
    return c;
}

void HAEngine::putbyte(int c) {
    if (produced >= room) throw (packing ? 19 : 12);
    if (output && putc(c, output) == EOF) throw 19;
    ++produced;
    if (!packing) {
        update(c);
        if (!(produced & 32767)) progress(32768);
    }
}

U32B HAEngine::run(int method, bool encode, FILE *src, FILE *dst, U32B size, U32B limit) {
    input = src;
    output = dst;
    remaining = size;
    room = limit;
    packing = encode;
    crc = 0xffffffff;
    for (unsigned i=0; i<256; ++i) {
        U32B x=i;
        for(int j=0;j<8;++j) x=(x>>1)^((x&1)?0xedb88320:0);
        table[i]=x;
    }
    switch(method) {
        case 0: while (remaining) putbyte(getbyte()); break;
        case 1: encode ? asc_pack() : asc_unpack(); break;
        case 2: encode ? hsc_pack() : hsc_unpack(); break;
        default: throw 24;
    }
    if (encode ? remaining != 0 : produced != room) throw 12;
    if (encode && consumed) progress(consumed);
    if (!encode && (produced & 32767)) progress(produced & 32767);
    return ~crc;
}
