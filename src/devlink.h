/* Developer "PC control" mode: the launcher loads PSPLink itself (see devlink.c). MIT. */
#ifndef PSPURP_DEVLINK_H
#define PSPURP_DEVLINK_H
/* 1 when <own_dir>/dev.txt exists; dir = the PSPLink folder to load from */
int devlink_wanted(const char *own_dir, char *dir, int dirlen);
int devlink_set(const char *own_dir, int on);   /* writes / removes dev.txt */
int devlink_load(const char *dir, char *err, int errlen);
int devlink_loaded(void);
int devlink_resident(void);   /* 1 when PSPLink was already running before devlink_load (not started by it) */
#endif
