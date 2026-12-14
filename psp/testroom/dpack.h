#ifndef DMC3PSP_TESTROOM_DPACK_H
#define DMC3PSP_TESTROOM_DPACK_H

/* Data packs (docs/DATA_FREE_EBOOT.md): a generated header's tables, read from DP_<NAME>.BIN beside the EBOOT
 * (tools/header2bin.py) instead of compiled in. */

void dp_set_folder(const char *folder);   /* where the packs are (the EBOOT's folder) */
/* Reads a pack whose symbol count is `symbols`: its data (relocated) and each table's offset into it (valid until the
 * next dp_read or dp_release). 0 on failure. */
int dp_read(const char *name, unsigned int symbols, const unsigned char **base, const unsigned int **offsets);
/* dp_read, then each table's pointer (slots[k] is the address of a `const T *`) set to its place in the data. */
int dp_load_slots(const char *name, unsigned int symbols, void *const *slots);
int dp_load_all(void);                    /* every converted header's pack (generated: dp_all.c); 0 on failure */
const char *dp_failed(void);              /* the first pack that didn't load */
void dp_release(void);                    /* frees the loaders' scratch once every pack is read */

#endif
