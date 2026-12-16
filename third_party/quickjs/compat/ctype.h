#pragma once
static __inline int isdigit(int c) { return c >= '0' && c <= '9'; }
static __inline int isalpha(int c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
static __inline int isalnum(int c) { return isdigit(c) || isalpha(c); }
static __inline int isspace(int c) { return c == ' ' || (c >= 9 && c <= 13); }
static __inline int isxdigit(int c) { return isdigit(c) || ((c | 32) >= 'a' && (c | 32) <= 'f'); }
static __inline int isupper(int c) { return c >= 'A' && c <= 'Z'; }
static __inline int islower(int c) { return c >= 'a' && c <= 'z'; }
static __inline int isprint(int c) { return c >= 32 && c < 127; }
static __inline int tolower(int c) { return isupper(c) ? c + 32 : c; }
static __inline int toupper(int c) { return islower(c) ? c - 32 : c; }
