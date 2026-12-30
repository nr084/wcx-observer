// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
// Included only for libudfread's udfread.c. XP's MSVCRT lacks strtok_s,
// and plain strtok would let concurrent archive reads share a cursor.
#include <string.h>

static char *udf_xp_token(char *input, const char *delimiters, char **cursor) {
    char *start=input ? input : *cursor;
    if (!start) return NULL;
    start+=strspn(start,delimiters);
    char *end=start+strcspn(start,delimiters);
    *cursor=*end ? end+1 : NULL;
    *end='\0';
    return *start ? start : NULL;
}

#define strtok_s udf_xp_token
