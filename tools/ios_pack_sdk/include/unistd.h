#pragma once
#include <_pack_types.h>
#define _SC_PAGESIZE 29
#define _SC_NPROCESSORS_ONLN 58
_PACK_BEGIN
int close(int);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
long sysconf(int);
unsigned sleep(unsigned);
int usleep(useconds_t);
pid_t getpid(void);
int unlink(const char *);
_PACK_END
