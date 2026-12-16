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
/* Packs loaded later (lazy.c): with dp_alloc set, a pack's block comes from it (16-aligned) and dp_trim is told how
 * much of it to keep once the offsets are taken (0: a failed read, all of it back); dp_loaded gets the pack's slots. */
extern void *(*dp_alloc)(unsigned int size);
extern void (*dp_trim)(void *block, unsigned int keep);
extern void (*dp_loaded)(void *const *slots, unsigned int symbols);
void dp_release(void);                    /* frees the loaders' scratch once every pack is read */

/* BOOT_LOG.TXT beside the EBOOT (the folder dp_set_folder was given): what the boot did, line by line, on every boot,
 * so a run on a PSP shows what failed. boot_log_start empties it; each line is appended and the file closed again. */
void boot_log_start(void);
void boot_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void boot_heap(unsigned int *free_kb, unsigned int *largest_kb);   /* the heap now (malloc probe) */
void io_test_limits(int open_cap, int read_delay_us);   /* tests: the Memory Stick's open-file limit and slower reads */
int io_files_open(int *peak);                            /* files open now (and the most at once) */
void io_frame_take(unsigned int *main_us, unsigned int *other_us, unsigned int *opens, unsigned int *reads);   /* file calls' time since the last take */
void boot_mark(const char *what);   /* a line with the heap free after `what` */

#endif
