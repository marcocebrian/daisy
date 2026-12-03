#include <string.h>
/* Memory below 4 GB for everything game code can see: a page allocator over one reserved region, and a
   size-class allocator on top for HeapAlloc/malloc-style requests. */
#include "pe2.h"
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
typedef struct { uint32_t start, len; } range;
static range *g_free; static uint32_t g_nfree, g_capfree;

static void dump_low_map(void) {
    mach_vm_address_t addr = 0; mach_vm_size_t size;
    vm_region_basic_info_data_64_t info; mach_msg_type_number_t cnt; mach_port_t obj;
    while (addr < 0x100000000ull) {
        cnt = VM_REGION_BASIC_INFO_COUNT_64;
        if (mach_vm_region(mach_task_self(), &addr, &size, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &cnt, &obj)) break;
        if (addr >= 0x100000000ull) break;
        fprintf(stderr, "pe2: low mapping %#llx-%#llx prot %d\n", addr, addr + size, info.protection);
        addr += size;
    }
}
/* Release reservations that hold no pages (SM_EMPTY: e.g. the gaps a system library leaves between its segments
   when the 4 GB page zero is gone) inside [lo, hi). Real mappings are never touched. */
void pe2_claim(uint32_t lo, uint32_t hi) {
#ifdef __aarch64__
    (void)lo; (void)hi; return;          /* arm64: the window is ours alone, mapped before main */
#endif
    mach_vm_address_t addr = lo; mach_vm_size_t size;
    while (addr < hi) {
        vm_region_extended_info_data_t info; mach_msg_type_number_t cnt = VM_REGION_EXTENDED_INFO_COUNT; mach_port_t obj;
        mach_vm_address_t r = addr;
        if (mach_vm_region(mach_task_self(), &r, &size, VM_REGION_EXTENDED_INFO, (vm_region_info_t)&info, &cnt, &obj)) break;
        if (r >= hi) break;
        mach_vm_address_t s0 = r < lo ? lo : r, e0 = r + size > hi ? hi : r + size;
        if (info.share_mode == SM_EMPTY && info.pages_resident == 0) mach_vm_deallocate(mach_task_self(), s0, e0 - s0);
        addr = r + size;
    }
}

static void reserve_region(void) {
#ifdef __aarch64__
    /* the heap window is already mapped and zero (runtime/arm64/glue.c): all of it is free */
    g_capfree = 1 << 16; g_free = malloc(sizeof(range) * g_capfree);
    g_free[0] = (range){PE2_HEAP_LO, PE2_HEAP_HI - PE2_HEAP_LO}; g_nfree = 1;
    return;
#endif
    if (getenv("PE2_VMMAP")) dump_low_map();
    pe2_claim(PE2_HEAP_LO, PE2_HEAP_HI);
    g_capfree = 1 << 16; g_free = malloc(sizeof(range) * g_capfree); g_nfree = 0;
    /* every free gap in the heap window becomes heap; whatever is still mapped stays out of it */
    mach_vm_address_t addr = PE2_HEAP_LO, total = 0;
    while (addr < PE2_HEAP_HI) {
        mach_vm_address_t r = addr; mach_vm_size_t size = 0;
        vm_region_basic_info_data_64_t info; mach_msg_type_number_t cnt = VM_REGION_BASIC_INFO_COUNT_64; mach_port_t obj;
        kern_return_t kr = mach_vm_region(mach_task_self(), &r, &size, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &cnt, &obj);
        mach_vm_address_t gap_end = kr || r > PE2_HEAP_HI ? PE2_HEAP_HI : r;
        if (gap_end > addr) {
            vm_address_t a = addr;
            if (vm_allocate(mach_task_self(), &a, gap_end - addr, VM_FLAGS_FIXED) == KERN_SUCCESS) {
                g_free[g_nfree++] = (range){(uint32_t)addr, (uint32_t)(gap_end - addr)}; total += gap_end - addr;
            }
        }
        if (kr || r >= PE2_HEAP_HI) break;
        if (getenv("PE2_VMMAP")) fprintf(stderr, "pe2: heap skips %#llx-%#llx\n", r, r + size);
        addr = r + size;
    }
    if (total < (256u << 20)) { fprintf(stderr, "pe2: only %llu MB of low memory is free\n", total >> 20); exit(70); }
    if (getenv("PE2_VMMAP")) fprintf(stderr, "pe2: low heap %llu MB in %u ranges\n", total >> 20, g_nfree);
}

/* sizes come from game code: anything that would wrap the 32-bit rounding below is refused */
#define MAX_ALLOC 0x7fff0000u
static volatile uint64_t g_pages_used;   /* bytes of the low heap handed out (pages_alloc minus pages_free) */
uint64_t pe2_low_used(void) { return g_pages_used; }
static uint32_t drain_dirty_locked(void);
static uint32_t pages_alloc_locked(uint32_t size) {
    if (!g_free) reserve_region();
    if (size == 0 || size > MAX_ALLOC) return 0;
    size = (size + 0xfff) & ~0xfffu;
    for (int pass = 0; pass < 2; pass++, drain_dirty_locked())
    for (uint32_t i = 0; i < g_nfree; i++)
        if (g_free[i].len >= size) {
            uint32_t a = g_free[i].start;
            g_free[i].start += size; g_free[i].len -= size;
            if (!g_free[i].len) { memmove(g_free + i, g_free + i + 1, (g_nfree - i - 1) * sizeof(range)); g_nfree--; }
            g_pages_used += size;
            return a;
        }
    return 0;
}

uint32_t pages_alloc(uint32_t size) {
    pthread_mutex_lock(&g_lock);
    uint32_t a = pages_alloc_locked(size);
    pthread_mutex_unlock(&g_lock);
    return a;   /* fresh from the reservation or zeroed on free, so always zero */
}

/* zero [addr, addr + size) by remapping. Only whole 16 KB pages are remapped (the hardware page on Apple silicon); the
   4 KB ends are cleared in place. A program under Rosetta sees 4 KB pages, and a hardware page remapped in 4 KB pieces
   is no longer memory Metal can use without copying: Direct3D buffers placed there later got no Metal buffer
   (newBufferWithBytesNoCopy returned nil) and their draws were dropped */
void pages_zero(uint32_t addr, uint32_t size) {
    uint32_t lo = (addr + 0x3fff) & ~0x3fffu, hi = (addr + size) & ~0x3fffu;
    if (hi > lo) {
        memset(P(addr), 0, lo - addr); memset(P(hi), 0, addr + size - hi);
        mmap(P(lo), hi - lo, PROT_READ | PROT_WRITE, MAP_FIXED | MAP_ANON | MAP_PRIVATE, -1, 0);
    } else memset(P(addr), 0, size);
}

static void free_insert_locked(uint32_t addr, uint32_t size) {   /* g_lock held */
    g_pages_used -= size;
    uint32_t i = 0;
    while (i < g_nfree && g_free[i].start < addr) i++;
    if (g_nfree + 1 > g_capfree) { g_capfree *= 2; g_free = realloc(g_free, sizeof(range) * g_capfree); }
    memmove(g_free + i + 1, g_free + i, (g_nfree - i) * sizeof(range)); g_nfree++;
    g_free[i] = (range){addr, size};
    if (i + 1 < g_nfree && g_free[i].start + g_free[i].len == g_free[i + 1].start) {
        g_free[i].len += g_free[i + 1].len;
        memmove(g_free + i + 1, g_free + i + 2, (g_nfree - i - 2) * sizeof(range)); g_nfree--;
    }
    if (i > 0 && g_free[i - 1].start + g_free[i - 1].len == g_free[i].start) {
        g_free[i - 1].len += g_free[i].len;
        memmove(g_free + i, g_free + i + 1, (g_nfree - i - 1) * sizeof(range)); g_nfree--;
    }
}

/* Freed pages are zeroed (pages_zero: a remap, a system call) on a thread of their own and only then go back to the
   free list. Done in pages_free on the caller's thread, it was a fifth of C&C 3's main thread in a big battle: the
   game makes and releases textures all the time, and Direct3D gives back their CPU copies at each Present. Until a
   range is zeroed it is not handed out; an allocation that finds nothing zeroes the waiting ranges itself. */
static range *g_dirty; static uint32_t g_ndirty, g_capdirty;
static pthread_mutex_t g_dirty_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_dirty_cv = PTHREAD_COND_INITIALIZER;
static int take_dirty(range *r) {   /* g_dirty_lock held */
    if (!g_ndirty) return 0;
    *r = g_dirty[--g_ndirty]; return 1;
}
static void *zeroer(void *u) {
    (void)u; pthread_setname_np("daisy.pages");
    for (;;) {
        range r;
        pthread_mutex_lock(&g_dirty_lock);
        while (!take_dirty(&r)) pthread_cond_wait(&g_dirty_cv, &g_dirty_lock);
        pthread_mutex_unlock(&g_dirty_lock);
        pages_zero(r.start, r.len);
        pthread_mutex_lock(&g_lock); free_insert_locked(r.start, r.len); pthread_mutex_unlock(&g_lock);
    }
    return 0;
}
static void zeroer_start(void) {
    pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_set_qos_class_np(&at, QOS_CLASS_UTILITY, 0);
    if (pthread_create(&t, &at, zeroer, 0)) g_capdirty = (uint32_t)-1;   /* no thread: zero in place */
    pthread_attr_destroy(&at);
}
static uint32_t drain_dirty_locked(void) {   /* g_lock held: zero what still waits, here */
    uint32_t n = 0; range r;
    for (;;) {
        pthread_mutex_lock(&g_dirty_lock); int got = take_dirty(&r); pthread_mutex_unlock(&g_dirty_lock);
        if (!got) return n;
        pages_zero(r.start, r.len); free_insert_locked(r.start, r.len); n++;
    }
}
void pages_free(uint32_t addr, uint32_t size) {
    if (!size || size > MAX_ALLOC || addr < PE2_HEAP_LO || addr + size > PE2_HEAP_HI || addr + size < addr) return;
    size = (size + 0xfff) & ~0xfffu;
    static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, zeroer_start);
    if (g_capdirty == (uint32_t)-1) {   /* no zeroing thread */
        pages_zero(addr, size); pthread_mutex_lock(&g_lock); free_insert_locked(addr, size); pthread_mutex_unlock(&g_lock); return;
    }
    pthread_mutex_lock(&g_dirty_lock);
    if (g_ndirty == g_capdirty) { g_capdirty = g_capdirty ? 2 * g_capdirty : 256; g_dirty = realloc(g_dirty, sizeof(range) * g_capdirty); }
    g_dirty[g_ndirty++] = (range){addr, size};
    pthread_cond_signal(&g_dirty_cv);
    pthread_mutex_unlock(&g_dirty_lock);
}

/* size classes: 16-byte header {u32 size; u32 cls; u64 magic-ish}; class LARGE = own pages */
#define NCLS 40
#define LARGE 0xffffu
#define MAXSMALL 32768u
/* a small block's 16-byte header: size, class, and while it is free, the free list's link (bytes 8-15). FREED marks a
   free block's size word, so a second free of it is caught instead of putting it on the list twice. */
#define FREED 0x80000000u
#include <execinfo.h>
static uint32_t cls_size[NCLS], ncls;
static void *cls_free[NCLS];
static void init_classes(void) {
    uint32_t s = 16;
    while (s <= MAXSMALL && ncls < NCLS) { cls_size[ncls++] = s; s = s < 128 ? s + 16 : (s + s / 4 + 15) & ~15u; }
    cls_size[ncls - 1] = MAXSMALL;
}
static uint32_t cls_for(uint32_t n) { for (uint32_t i = 0; i < ncls; i++) if (cls_size[i] >= n) return i; return LARGE; }

void *lo_alloc(uint32_t size, int zero) {
    if (size > MAX_ALLOC) return 0;
    uint32_t need = size + 16;
    pthread_mutex_lock(&g_lock);
    if (!ncls) init_classes();
    uint32_t c = cls_for(need);
    uint8_t *blk;
    if (c == LARGE) {
        /* +64: programs read a few bytes past a block's end (TrackMania's memcpy tail reads 8 bytes as two dwords).
           On Windows the heap always continues there; here a block ending on a page edge met an unmapped page. */
        uint32_t a = pages_alloc_locked(need + 64);
        pthread_mutex_unlock(&g_lock);
        if (!a) { static int said; if (said++ < 5) fprintf(stderr, "pe2: low memory (below 4 GB) exhausted: %u bytes not available\n", size); return 0; }
        blk = P(a);
        ((uint32_t *)blk)[0] = size; ((uint32_t *)blk)[1] = LARGE;
        return blk + 16;                         /* fresh pages are zero */
    }
    if (!cls_free[c]) {                          /* carve a 256 KB span into blocks of this class */
        uint32_t span = 256 << 10, bs = cls_size[c];
        uint32_t a = pages_alloc_locked(span);
        if (!a) { pthread_mutex_unlock(&g_lock); return 0; }
        for (uint32_t o = 0; o + bs + 64 <= span; o += bs) {   /* the span's last 64 bytes stay readable slack */ uint8_t *p = P(a + o); ((uint32_t *)p)[0] = FREED; ((uint32_t *)p)[1] = c; *(void **)(p + 8) = cls_free[c]; cls_free[c] = p; }
    }
    blk = cls_free[c]; cls_free[c] = *(void **)(blk + 8);
    pthread_mutex_unlock(&g_lock);
    ((uint32_t *)blk)[0] = size; ((uint32_t *)blk)[1] = c;
    if (zero) memset(blk + 16, 0, size);
    return blk + 16;
}

/* Whether p can be a block this heap handed out: 16-byte aligned, inside the low heap's range, with a valid class in
   its header. A program that frees something else (Dungeon Crawl freed 0x46) had the header read from page zero. */
int lo_owns(const void *p) {
    uint32_t a = A32(p);
    if ((a & 15) || a < PE2_HEAP_LO + 16 || a >= PE2_HEAP_HI) return 0;
    uint32_t c = ((const uint32_t *)((const uint8_t *)p - 16))[1];
    return c == LARGE || c < ncls;
}
void lo_free(void *p) {
    if (!p) return;
    static int nofree = -1; if (nofree < 0) nofree = getenv("PE2_NOFREE") != 0;   /* diagnosis: a use after free stops when nothing is freed */
    if (nofree) return;
    if (!lo_owns(p)) { static int told; if (told++ < 8) fprintf(stderr, "pe2: free of a pointer DAISY did not allocate (%#x); ignored\n", A32(p)); return; }
    uint8_t *blk = (uint8_t *)p - 16;
    uint32_t c = ((uint32_t *)blk)[1];
    if (c == LARGE) {
        uint32_t sz = ((uint32_t *)blk)[0];
        if (sz & FREED) { static int told; if (told++ < 8) fprintf(stderr, "pe2: a large block was freed twice (%p); the second free is ignored\n", p); return; }
        ((uint32_t *)blk)[0] = sz | FREED; pages_free(A32(blk), sz + 16 + 64); return;   /* the size lo_alloc took, slack included */
    }
    if (c >= ncls) { fprintf(stderr, "pe2: lo_free of bad pointer %p\n", p); return; }
    pthread_mutex_lock(&g_lock);
    if (((uint32_t *)blk)[0] & FREED) {         /* freed twice: a second owner would get it and both would write it */
        pthread_mutex_unlock(&g_lock);
        static int told; if (told++ < 8) { fprintf(stderr, "pe2: a block was freed twice (%p); the second free is ignored\n", p); void *bt[12]; int n = backtrace(bt, 12); backtrace_symbols_fd(bt, n, 2); }
        return;
    }
    ((uint32_t *)blk)[0] |= FREED; *(void **)(blk + 8) = cls_free[c]; cls_free[c] = blk;
    pthread_mutex_unlock(&g_lock);
}

uint32_t lo_size(void *p) { return p ? ((uint32_t *)((uint8_t *)p - 16))[0] : 0; }

void *lo_realloc(void *p, uint32_t size, int zero) {
    if (!p) return lo_alloc(size, zero);
    uint32_t old = lo_size(p);
    void *n = lo_alloc(size, 0);
    if (!n) return 0;
    memcpy(n, p, old < size ? old : size);
    if (zero && size > old) memset((uint8_t *)n + old, 0, size - old);
    lo_free(p);
    return n;
}

char *lo_strdup(const char *s) { size_t n = strlen(s) + 1; char *d = lo_alloc(n, 0); memcpy(d, s, n); return d; }
