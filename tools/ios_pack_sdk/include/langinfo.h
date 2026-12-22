#pragma once
#include <_pack_types.h>
#define CODESET 0
_PACK_BEGIN
char *nl_langinfo(int);
char *nl_langinfo_l(int, locale_t);
_PACK_END
