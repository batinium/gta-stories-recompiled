// The C library of an iPhone, as far as a game pack needs it: written for this project from the C and POSIX standards and the
// published arm64 ABI of Apple's systems (sizes and constants, checked by tools/ios_pack_check.py). Not Apple's headers: a player's
// Windows or Linux PC builds the pack without Xcode and without anything of Apple's. Only what LLVM's libc++ and the recompiled
// code ask for is declared; a missing name is added here, not taken from an SDK.
#pragma once
#define __DARWIN_C_LEVEL 900000L
#ifdef __cplusplus
#define _PACK_BEGIN extern "C" {
#define _PACK_END }
#define _PACK_NOEXCEPT noexcept
#else
#define _PACK_BEGIN
#define _PACK_END
#define _PACK_NOEXCEPT
#endif
#include <stddef.h>
#include <stdarg.h>
typedef signed char __int8_t;
typedef unsigned char __uint8_t;
typedef short __int16_t;
typedef unsigned short __uint16_t;
typedef int __int32_t;
typedef unsigned int __uint32_t;
typedef long long __int64_t;
typedef unsigned long long __uint64_t;
typedef long ssize_t;
typedef long long off_t;
typedef long time_t;
typedef unsigned long clock_t;
typedef int suseconds_t;
typedef unsigned int useconds_t;
typedef int pid_t;
typedef unsigned int uid_t;
typedef unsigned int gid_t;
typedef unsigned short mode_t;
typedef int dev_t;
typedef unsigned long long ino_t;
typedef unsigned short nlink_t;
typedef int wint_t;
typedef unsigned int wctype_t;
typedef int wctrans_t;
typedef union { char __mbstate8[128]; long long _mbstateL; } mbstate_t;
typedef struct _xlocale *locale_t;
struct timespec { time_t tv_sec; long tv_nsec; };
struct timeval { time_t tv_sec; suseconds_t tv_usec; };
struct tm;
typedef struct __sFILE FILE;
