#include "dpack.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include <pspiofilemgr.h>
#include <psputils.h>
#include <pspdebug.h>
#include <pspthreadman.h>
#include <pspsysmem.h>
#include <stdarg.h>

/* 'DPK1', u32 symbols, u32 relocations, u32 data bytes, u32 offsets[symbols], u32 relocations[...], 16-aligned, then
 * the data. A relocation is a data word holding an offset into the data: the data's address is added to it. */
static char folder[256];
static char failed[64];
static char fail_reason[80];   /* the boot log's: why the last read failed */
/* The pack read last: its block holds the data, then its offsets and relocations, which the loader reads at once. The
 * next read (or dp_release) shrinks it to the data in place, so the freed tail rejoins the top of the heap and the
 * packs sit end to end with no holes between them. */
static unsigned char *last_block;
void *(*dp_alloc)(unsigned int size);
void (*dp_trim)(void *block, unsigned int keep);
void (*dp_loaded)(void *const *slots, unsigned int symbols);
static unsigned int last_data;

static void shrink_last(void) {
    if (last_block && realloc(last_block, last_data ? last_data : 16) != last_block) {   /* newlib shrinks in place */
        pspDebugScreenInit();
        pspDebugScreenPrintf("dpack: a pack moved while shrinking\n");
        sceKernelSleepThread();
    }
    last_block = 0;
}

void dp_set_folder(const char *f) { snprintf(folder, sizeof folder, "%s", f); }

/* Every file open in the game passes here (the link wraps sceIoOpen, sceIoClose and sceIoRead, newlib's fopen's
 * included): the files open at once are counted, and the boot log gets each new peak past IO_WARN and every open that
 * fails for a reason other than a missing file. The Memory Stick takes only a few files open at once, PSPLINK's host0
 * and PPSSPP any number: io_test_limits (IO_OPEN_CAP.TXT, IO_READ_DELAY_US.TXT) makes them fail and wait as it does. */
#define IO_WARN 8
#define IO_EMFILE 0x80010018   /* too many files open */
#define IO_ENOENT 0x80010002   /* no such file: the game's checks for optional files */
SceUID __real_sceIoOpen(const char *file, int flags, SceMode mode);
int __real_sceIoClose(SceUID fd);
int __real_sceIoRead(SceUID fd, void *data, SceSize size);
static volatile int io_open_now, io_open_peak, io_logging;
static int io_open_cap, io_read_delay_us;
SceOff __real_sceIoLseek(SceUID fd, SceOff offset, int whence);
/* Time spent in file calls since io_frame_take, the game's own thread apart from the others (music, sounds, movies'):
 * reads from the Memory Stick in the middle of a frame are what make it slow there and not over host0. */
static SceUID io_main;
static volatile unsigned int io_main_us, io_other_us, io_opens, io_reads;
static void io_time(unsigned int t0, int open) {
    unsigned int us = sceKernelGetSystemTimeLow() - t0;
    if (sceKernelGetThreadId() == io_main) io_main_us += us; else io_other_us += us;
    if (open) ++io_opens; else ++io_reads;
}
void io_frame_take(unsigned int *main_us, unsigned int *other_us, unsigned int *opens, unsigned int *reads) {
    *main_us = io_main_us; *other_us = io_other_us; *opens = io_opens; *reads = io_reads;
    io_main_us = io_other_us = io_opens = io_reads = 0;
}
static void boot_log_write(const char *text, int truncate);
SceUID __wrap_sceIoOpen(const char *file, int flags, SceMode mode) {
    SceUID fd;
    int now, logging = io_logging;
    unsigned int t0 = sceKernelGetSystemTimeLow();
    if (io_open_cap && !logging && io_open_now >= io_open_cap) fd = IO_EMFILE;   /* the stick's limit, as a test */
    else fd = __real_sceIoOpen(file, flags, mode);
    if (!logging) io_time(t0, 1);
    if (fd >= 0) {
        now = ++io_open_now;
        if (now > io_open_peak) {
            io_open_peak = now;
            if (now > IO_WARN && !logging) boot_log("open files: %d at once (opening %s)", now, file);
        }
    } else if ((unsigned int)fd != IO_ENOENT && !logging) {
        boot_log("open FAILED %08x: %s (%d files open)", (unsigned int)fd, file, io_open_now);
    }
    return fd;
}
int __wrap_sceIoClose(SceUID fd) {
    int r = __real_sceIoClose(fd);
    if (r >= 0 && io_open_now > 0) --io_open_now;
    return r;
}
int __wrap_sceIoRead(SceUID fd, void *data, SceSize size) {
    unsigned int t0 = sceKernelGetSystemTimeLow();
    int r;
    if (io_read_delay_us) sceKernelDelayThread((SceUInt)io_read_delay_us);
    r = __real_sceIoRead(fd, data, size);
    io_time(t0, 0);
    return r;
}
SceOff __wrap_sceIoLseek(SceUID fd, SceOff offset, int whence) {
    unsigned int t0 = sceKernelGetSystemTimeLow();
    SceOff r = __real_sceIoLseek(fd, offset, whence);
    io_time(t0, 0);
    return r;
}
void io_test_limits(int open_cap, int read_delay_us) {
    io_open_cap = open_cap > 0 ? open_cap : 0;
    io_read_delay_us = read_delay_us > 0 ? read_delay_us : 0;
    boot_log("io test limits: at most %d files open (0 none), %d us a read", io_open_cap, io_read_delay_us);
}
int io_files_open(int *peak) { if (peak) *peak = io_open_peak; return io_open_now; }

static void boot_log_write(const char *text, int truncate) {
    char path[320];
    SceUID fd;
    snprintf(path, sizeof path, "%sBOOT_LOG.TXT", folder);
    io_logging = 1;   /* the log's own open: not capped, and a failure isn't logged (from inside the log) */
    fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | (truncate ? PSP_O_TRUNC : PSP_O_APPEND), 0777);
    io_logging = 0;
    if (fd < 0) return;
    sceIoWrite(fd, text, strlen(text));
    sceIoClose(fd);
}
void boot_log_start(void) { io_main = sceKernelGetThreadId(); boot_log_write("", 1); }
void boot_log(const char *fmt, ...) {
    char line[384];
    static unsigned int t0;
    unsigned int now = sceKernelGetSystemTimeLow(), n;
    va_list ap;
    if (!t0) t0 = now;
    n = (unsigned int)snprintf(line, sizeof line, "%7u ms  ", (now - t0) / 1000u);   /* since the log began */
    va_start(ap, fmt);
    vsnprintf(line + n, sizeof line - 2 - n, fmt, ap);
    va_end(ap);
    strcat(line, "\r\n");
    boot_log_write(line, 0);
}
void boot_heap(unsigned int *free_kb, unsigned int *largest_kb) {
    unsigned int step = 16u << 20, total = 0, largest = 0;
    void *blocks[64];
    int count = 0, i;
    while (step >= (64u << 10) && count < 64) {
        void *p = malloc(step);
        if (p) { blocks[count++] = p; total += step; if (step > largest) largest = step; }
        else step /= 2u;
    }
    for (i = 0; i < count; ++i) free(blocks[i]);
    if (largest) {   /* the largest block, to 64 KB */
        unsigned int lo = largest, hi = total + (64u << 10);   /* no block is bigger than what's free */
        while (hi - lo > (64u << 10)) {
            unsigned int mid = ((lo + hi) / 2u) & ~0xffffu;
            void *p = malloc(mid);
            if (p) { free(p); lo = mid; } else hi = mid;
        }
        largest = lo;
    }
    *free_kb = total >> 10;
    *largest_kb = largest >> 10;
}
void boot_mark(const char *what) {
    unsigned int hf, hl;
    boot_heap(&hf, &hl);
    boot_log("after %s: heap free %u KB, largest %u KB; %d files open (peak %d)", what, hf, hl, io_open_now, io_open_peak);
}
void dp_release(void) { shrink_last(); }
const char *dp_failed(void) { return failed[0] ? failed : 0; }

int dp_read(const char *name, unsigned int symbols, const unsigned char **base, const unsigned int **offsets) {
    char path[320];
    unsigned int head[4], *table, k, header_bytes, data_bytes;
    unsigned char *data;
    SceUID fd;
    snprintf(path, sizeof path, "%s%s", folder, name);
    fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) { snprintf(fail_reason, sizeof fail_reason, "open %08x", (unsigned int)fd); goto fail; }
    if (sceIoRead(fd, head, sizeof head) != (int)sizeof head || memcmp(head, "DPK1", 4) != 0 || head[1] != symbols) { snprintf(fail_reason, sizeof fail_reason, "header"); sceIoClose(fd); goto fail; }
    header_bytes = (16 + 4 * (head[1] + head[2]) + 15) & ~15u;
    if (!dp_alloc) shrink_last();
    data_bytes = (head[3] + 15) & ~15u;
    data = dp_alloc ? dp_alloc(data_bytes + 4 * (head[1] + head[2]) + 16) : memalign(16, data_bytes + 4 * (head[1] + head[2]) + 16);
    table = data ? (unsigned int *)(data + data_bytes) : 0;
    if (!data || sceIoRead(fd, table, 4 * (head[1] + head[2])) != (int)(4 * (head[1] + head[2])) ||
        sceIoLseek(fd, header_bytes, PSP_SEEK_SET) != header_bytes || sceIoRead(fd, data, head[3]) != (int)head[3]) {
        if (!data) snprintf(fail_reason, sizeof fail_reason, "memory: %u bytes", data_bytes + 4 * (head[1] + head[2]) + 16);
        else snprintf(fail_reason, sizeof fail_reason, "read");
        sceIoClose(fd);
        if (dp_alloc) { if (data) dp_trim(data, 0); } else free(data);
        goto fail;
    }
    sceIoClose(fd);
    for (k = 0; k < head[2]; ++k) {   /* the pointers: offsets into the data, now addresses */
        unsigned int at = table[head[1] + k], v;
        memcpy(&v, data + at, 4);
        v += (unsigned int)data;
        memcpy(data + at, &v, 4);
    }
    sceKernelDcacheWritebackRange(data, head[3]);
    *base = data;
    *offsets = table;   /* the tables' offsets, for the loader to take at once (the tail is given back next read) */
    if (!dp_alloc) last_block = data;   /* (an allocator's block: trimmed once the offsets are taken, dp_load_slots) */
    last_data = data_bytes;
    return 1;
fail:
    if (!failed[0]) snprintf(failed, sizeof failed, "%s", name);
    return 0;
}

int dp_load_slots(const char *name, unsigned int symbols, void *const *slots) {
    const unsigned char *base;
    const unsigned int *offsets;
    unsigned int k;
    if (dp_alloc) for (k = 0; k < symbols; ++k) *(const unsigned char **)slots[k] = 0;
    if (!dp_read(name, symbols, &base, &offsets)) { boot_log("pack %s FAILED: %s", name, fail_reason); return 0; }
    for (k = 0; k < symbols; ++k) *(const unsigned char **)slots[k] = base + offsets[k];
    if (dp_alloc) { dp_trim((void *)base, last_data); if (dp_loaded) dp_loaded(slots, symbols); }
    boot_log("pack %s ok %u bytes at %08x", name, last_data, (unsigned int)base);
    return 1;
}
