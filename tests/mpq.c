// Produce a small unencrypted test archive using StormLib's public writer.
#include <StormLib.h>
#include <stdio.h>
int wmain(int argc,wchar_t **argv) {
    HANDLE arc,file;
    if (argc!=2 || !SFileCreateArchive(argv[1],MPQ_CREATE_LISTFILE,16,&arc)) return 1;
    if (!SFileCreateFile(arc,"hello.txt",0,5,0,MPQ_FILE_COMPRESS,&file)) return 2;
    if (!SFileWriteFile(file,"hello",5,MPQ_COMPRESSION_ZLIB) || !SFileFinishFile(file)) return 3;
    return !SFileCloseArchive(arc);
}
