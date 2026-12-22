/* The memory allocator of the compiler when the app builds the game pack on the phone (docs/ANDROID.md "Build the pack on the
 * phone"): preloaded into clang only (tools/device_pack.py, SA_BUILD_MALLOC), never into the game or the launcher.
 *
 * Why: Android's allocator gives big blocks back to the system when they are freed and asks for them again a moment later, and
 * the kernel clears every page each time. clang does that all the time on the game's big VU1 files: one file took 29 million
 * page faults. This one keeps what it has: one reserved range of addresses, handed out from the front; a freed block goes on
 * the list of its size class and is used again. Nothing is returned before the program ends, which is after one file. Measured
 * on a Snapdragon 8 Elite Gen 5: one file 75 s -> 40 s, the same output; the price is memory, at most 690 MB a file, not 500.
 * What does not come from here (memory libc allocated for itself) is passed on to libc. */
#include <dlfcn.h>
#include <errno.h>
#include <malloc.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>

#define RANGE ((size_t)12 << 30) /* addresses, not memory: pages count when they are first used */
#define SMALL 1024               /* up to here a class every 16 bytes, above it eight classes between two powers of two */
#define CLASSES (SMALL / 16 + 1 + 8 * 32)
#define BIG 4096 /* from here a free block of up to WIDER classes more (twice the size) is used before new memory */
#define WIDER 8

typedef struct Head
{
    uint32_t class_;  /* of the block */
    uint32_t offset;  /* from the block's start to the caller's memory (more than a head for an aligned one) */
    size_t size;      /* the block's size, its head included */
} Head;
_Static_assert(sizeof(Head) == 16, "a head keeps 16-byte alignment");

typedef struct Free
{
    struct Free *next;
} Free;

static char *g_base, *g_next, *g_end;
static Free *g_free[CLASSES];
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static void lock(void) { pthread_mutex_lock(&g_lock); }
static void unlock(void) { pthread_mutex_unlock(&g_lock); }

static int ours(const void *p) { return g_base && (const char *)p >= g_base && (const char *)p < g_end; }

/* the class of `need` bytes, and the size every block of it has */
static uint32_t classOf(size_t need, size_t *size)
{
    if (need <= SMALL)
    {
        const uint32_t c = (uint32_t)((need + 15) / 16);
        *size = (size_t)c * 16;
        return c;
    }
    const int top = 63 - __builtin_clzll(need - 1);
    const size_t step = (size_t)1 << (top - 3);
    const size_t rounded = (need + step - 1) / step * step;
    *size = rounded;
    return (uint32_t)(SMALL / 16 + 1 + (top - 10) * 8 + (rounded / step - 9));
}

/* the size of a class's blocks (above SMALL) */
static size_t sizeOf(uint32_t c)
{
    if (c <= SMALL / 16)
        return (size_t)c * 16;
    const uint32_t n = c - (SMALL / 16 + 1);
    return ((size_t)1 << (n / 8 + 7)) * (n % 8 + 9);
}

static void *libc(const char *name)
{
    return dlsym(RTLD_NEXT, name);
}

static void *takeBlock(size_t want, size_t align)
{
    const size_t lead = align > 16 ? align + sizeof(Head) : sizeof(Head);
    size_t size;
    if (want > RANGE / 2)
        return NULL;
    uint32_t c = classOf(want + lead, &size);
    lock();
    if (!g_base)
    {
        char *r = mmap(NULL, RANGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (r != MAP_FAILED)
        {
            g_base = g_next = r;
            g_end = r + RANGE;
        }
    }
    char *block = NULL;
    /* a block of the class, or for a big one a free block of up to twice the size: it costs no new memory */
    uint32_t from = c;
    const uint32_t last = size >= BIG ? c + WIDER : c;
    while (from < last && !g_free[from])
        ++from;
    if (g_free[from])
    {
        block = (char *)g_free[from];
        g_free[from] = g_free[from]->next;
        c = from;
        size = sizeOf(from);
    }
    else if (g_base && size <= (size_t)(g_end - g_next))
    {
        block = g_next;
        g_next += size;
    }
    unlock();
    if (!block)
        return NULL;
    uintptr_t p = (uintptr_t)block + sizeof(Head);
    if (align > 16)
        p = (p + align - 1) & ~(uintptr_t)(align - 1);
    Head *h = (Head *)p - 1;
    h->class_ = c;
    h->offset = (uint32_t)(p - (uintptr_t)block);
    h->size = size;
    return (void *)p;
}

void *malloc(size_t n)
{
    void *p = takeBlock(n, 16);
    if (!p)
        errno = ENOMEM;
    return p;
}

void free(void *p)
{
    if (!p)
        return;
    if (!ours(p))
    {
        void (*other)(void *) = (void (*)(void *))libc("free");
        if (other)
            other(p);
        return;
    }
    const Head h = ((Head *)p)[-1];
    Free *f = (Free *)((char *)p - h.offset);
    lock();
    f->next = g_free[h.class_];
    g_free[h.class_] = f;
    unlock();
}

size_t malloc_usable_size(const void *p)
{
    if (!p)
        return 0;
    if (!ours(p))
    {
        size_t (*other)(const void *) = (size_t(*)(const void *))libc("malloc_usable_size");
        return other ? other(p) : 0;
    }
    const Head *h = (const Head *)p - 1;
    return h->size - h->offset;
}

void *calloc(size_t n, size_t each)
{
    size_t bytes;
    if (__builtin_mul_overflow(n, each, &bytes))
    {
        errno = ENOMEM;
        return NULL;
    }
    void *p = malloc(bytes);
    return p ? memset(p, 0, bytes) : NULL;
}

void *realloc(void *p, size_t n)
{
    if (!p)
        return malloc(n);
    if (!n)
    {
        free(p);
        return NULL;
    }
    const size_t have = malloc_usable_size(p);
    if (ours(p) && n <= have && n >= have / 2)
        return p;
    void *q = malloc(n);
    if (!q)
        return NULL;
    memcpy(q, p, have < n ? have : n);
    free(p);
    return q;
}

int posix_memalign(void **out, size_t align, size_t n)
{
    if (align < sizeof(void *) || (align & (align - 1)) || align > ((size_t)1 << 30))
        return EINVAL;
    void *p = takeBlock(n, align);
    if (!p)
        return ENOMEM;
    *out = p;
    return 0;
}

void *memalign(size_t align, size_t n)
{
    size_t a = 16;
    while (a < align && a < ((size_t)1 << 30))
        a <<= 1;
    void *p = takeBlock(n, a);
    if (!p)
        errno = ENOMEM;
    return p;
}

void *aligned_alloc(size_t align, size_t n) { return memalign(align, n); }
