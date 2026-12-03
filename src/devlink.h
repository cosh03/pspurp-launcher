/* Developer "PC control" mode: the launcher loads PSPLink itself (see devlink.c). MIT. */
#ifndef PSPURP_DEVLINK_H
#define PSPURP_DEVLINK_H
/* 1 when <own_dir>/dev.txt exists; dir = the PSPLink folder to load from */
int devlink_wanted(const char *own_dir, char *dir, int dirlen);
int devlink_set(const char *own_dir, int on);   /* writes / removes dev.txt */
int devlink_load(const char *dir, char *err, int errlen);
int devlink_loaded(void);
int devlink_resident(void);
int devlink_kind(void);            /* 0 PSPLink, 1 pspurp-link (dev.txt "link=pspurp-link") */
const char *devlink_name(void);
/* pspurp-link stops / restarts its own USB around sleep (its power callback): the launcher leaves it alone */
#define devlink_launcher_owns_sleep() (devlink_loaded() && !devlink_kind())   /* 1 when PSPLink was already running before devlink_load (not started by it) */
#endif
