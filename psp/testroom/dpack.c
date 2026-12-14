#include "dpack.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include <pspiofilemgr.h>
#include <psputils.h>
#include <pspdebug.h>
#include <pspthreadman.h>

/* 'DPK1', u32 symbols, u32 relocations, u32 data bytes, u32 offsets[symbols], u32 relocations[...], 16-aligned, then
 * the data. A relocation is a data word holding an offset into the data: the data's address is added to it. */
static char folder[256];
static char failed[64];
/* The pack read last: its block holds the data, then its offsets and relocations, which the loader reads at once. The
 * next read (or dp_release) shrinks it to the data in place, so the freed tail rejoins the top of the heap and the
 * packs sit end to end with no holes between them. */
static unsigned char *last_block;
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
void dp_release(void) { shrink_last(); }
const char *dp_failed(void) { return failed[0] ? failed : 0; }

int dp_read(const char *name, unsigned int symbols, const unsigned char **base, const unsigned int **offsets) {
    char path[320];
    unsigned int head[4], *table, k, header_bytes, data_bytes;
    unsigned char *data;
    SceUID fd;
    snprintf(path, sizeof path, "%s%s", folder, name);
    fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) goto fail;
    if (sceIoRead(fd, head, sizeof head) != (int)sizeof head || memcmp(head, "DPK1", 4) != 0 || head[1] != symbols) { sceIoClose(fd); goto fail; }
    header_bytes = (16 + 4 * (head[1] + head[2]) + 15) & ~15u;
    shrink_last();
    data_bytes = (head[3] + 15) & ~15u;
    data = memalign(16, data_bytes + 4 * (head[1] + head[2]) + 16);
    table = data ? (unsigned int *)(data + data_bytes) : 0;
    if (!data || sceIoRead(fd, table, 4 * (head[1] + head[2])) != (int)(4 * (head[1] + head[2])) ||
        sceIoLseek(fd, header_bytes, PSP_SEEK_SET) != header_bytes || sceIoRead(fd, data, head[3]) != (int)head[3]) {
        sceIoClose(fd);
        free(data);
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
    last_block = data;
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
    if (!dp_read(name, symbols, &base, &offsets)) return 0;
    for (k = 0; k < symbols; ++k) *(const unsigned char **)slots[k] = base + offsets[k];
    return 1;
}
