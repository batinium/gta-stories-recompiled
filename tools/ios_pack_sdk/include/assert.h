#include <_pack_types.h>
#undef assert
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
_PACK_BEGIN
__attribute__((noreturn, cold)) void __assert_rtn(const char *, const char *, int, const char *);
_PACK_END
#define assert(e) (__builtin_expect(!(e), 0) ? __assert_rtn(__func__, __FILE__, __LINE__, #e) : (void)0)
#endif
