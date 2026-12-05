/* Memory Stick write guard + the PSPURP card lock (cardio.c) */
#ifndef PSPURP_CARDIO_H
#define PSPURP_CARDIO_H
#include <psptypes.h>

#define CARDIO_USER_FLOOR_KB 1024     /* below it no card write starts (HW 2026-12-04: the card broke near 1 MB) */
#define CARDIO_ERR_MEM 0x80020190u    /* SCE_KERNEL_ERROR_NO_MEMORY */
#define CARDIO_ERR_BUSY 0x80010010u   /* EBUSY */

void cardio_init(void);                 /* from the main thread, before any other thread writes */
void cardio_set_try_thread(SceUID thid);   /* that thread never waits for the lock (the power callback's) */
int  cardio_lock(int ms);               /* ms < 0 forever, 0 try; 1 = held (recursive per thread) */
void cardio_unlock(void);
int  cardio_menu_linked(void);          /* the menu plugin's shared lock is in use */
int  cardio_menu_state(void);           /* bit 0 menu open, bit 1 sleep under way (0 without the plugin) */
int  cardio_menu_peek(void);            /* the same, not counted as the launcher's per-frame cooperation */
int  cardio_mem_ok(void);
unsigned cardio_user_free_kb(void);
extern volatile unsigned cardio_refused_mem, cardio_refused_busy, cardio_low_kb;
#endif
