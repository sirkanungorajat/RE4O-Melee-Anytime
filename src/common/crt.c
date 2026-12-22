/*
 * crt.c - tiny freestanding replacements for the few C runtime pieces the
 * compiler may emit calls to. No global constructors, no TLS, no exceptions.
 */
#include "mini_win.h"

int _fltused = 1;

#pragma function(memset)
void* memset(void* dst, int v, unsigned int n)
{
    u8* d = (u8*)dst;
    while (n--) *d++ = (u8)v;
    return dst;
}

#pragma function(memcpy)
void* memcpy(void* dst, const void* src, unsigned int n)
{
    u8* d = (u8*)dst;
    const u8* s = (const u8*)src;
    while (n--) *d++ = *s++;
    return dst;
}

#pragma function(memcmp)
int memcmp(const void* a, const void* b, unsigned int n)
{
    const u8* x = (const u8*)a;
    const u8* y = (const u8*)b;
    for (; n; --n, ++x, ++y)
        if (*x != *y) return *x < *y ? -1 : 1;
    return 0;
}
