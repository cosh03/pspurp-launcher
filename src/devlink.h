/* Developer "PC control" mode: the launcher loads PSPLink itself (see devlink.c). MIT. */
#ifndef PSPURP_DEVLINK_H
#define PSPURP_DEVLINK_H
/* 1 when <own_dir>/dev.txt exists; dir = the link folder to load from. Developer mode loads pspurp-link (its
 * "dev" mode: shell, tty, crash capture as link.ini says) unless dev.txt says "link=psplink" (old PSPLink). */
int devlink_wanted(const char *own_dir, char *dir, int dirlen);
/* the everyday link: pspurp-link in "user" mode (host0: + its own power callback), loaded when the cable is in */
#define DEVLINK_OURS_DIR "ms0:/PSP/GAME/PSPURPLINK"
int devlink_load_user(char *err, int errlen);
int devlink_dev_mode(void);        /* 1 when the loaded link runs with the developer extras (not "user") */
unsigned devlink_version(void);
/* the link's transfer progress (pspurp-link fills it; xfer_status.h) */
struct xfer_status;
extern struct xfer_status devlink_xs;    /* the loaded link's module version (major << 8 | minor), 0 unknown */
int devlink_set(const char *own_dir, int on);   /* writes / removes dev.txt */
int devlink_load(const char *dir, char *err, int errlen);
int devlink_loaded(void);
int devlink_resident(void);
int devlink_kind(void);            /* 0 PSPLink, 1 pspurp-link (dev.txt "link=pspurp-link") */
const char *devlink_name(void);
/* pspurp-link stops / restarts its own USB around sleep (its power callback): the launcher leaves it alone */
#define devlink_launcher_owns_sleep() (devlink_loaded() && !devlink_kind())   /* 1 when PSPLink was already running before devlink_load (not started by it) */
#endif
