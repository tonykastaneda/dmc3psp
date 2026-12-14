#include "dpack.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include <pspiofilemgr.h>
#include <psputils.h>

/* 'DPK1', u32 symbols, u32 relocations, u32 data bytes, u32 offsets[symbols], u32 relocations[...], 16-aligned, then
 * the data. A relocation is a data word holding an offset into the data: the data's address is added to it. */
static char folder[256];
static char failed[64];

void dp_set_folder(const char *f) { snprintf(folder, sizeof folder, "%s", f); }
const char *dp_failed(void) { return failed[0] ? failed : 0; }

int dp_read(const char *name, unsigned int symbols, const unsigned char **base, const unsigned int **offsets) {
    char path[320];
    unsigned int head[4], *table, k, header_bytes;
    unsigned char *data;
    SceUID fd;
    snprintf(path, sizeof path, "%s%s", folder, name);
    fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) goto fail;
    if (sceIoRead(fd, head, sizeof head) != (int)sizeof head || memcmp(head, "DPK1", 4) != 0 || head[1] != symbols) { sceIoClose(fd); goto fail; }
    header_bytes = (16 + 4 * (head[1] + head[2]) + 15) & ~15u;
    table = malloc(4 * (head[1] + head[2]));
    data = memalign(16, head[3] ? head[3] : 16);
    if (!table || !data || sceIoRead(fd, table, 4 * (head[1] + head[2])) != (int)(4 * (head[1] + head[2])) ||
        sceIoLseek(fd, header_bytes, PSP_SEEK_SET) != header_bytes || sceIoRead(fd, data, head[3]) != (int)head[3]) {
        sceIoClose(fd);
        free(table);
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
    *offsets = table;   /* kept: the tables' offsets (the relocations after them are spent) */
    return 1;
fail:
    if (!failed[0]) snprintf(failed, sizeof failed, "%s", name);
    return 0;
}
