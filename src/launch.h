#ifndef PSPURP_LAUNCH_H
#define PSPURP_LAUNCH_H
int path_exists(const char *p);
/* The storage the launcher runs from ("ms0:", or "ef0:" on a PSP Go's internal storage): the device of argv[0].
 * Every PSPURP file (PSP/PSPURP/..., the link, RetroArch) is on that device. launch_root_set at start;
 * rootp("ms0:/PSP/PSPURP/x") = the same path on that device (one of 8 rotating buffers: use it at once). */
void launch_root_set(const char *own_path);
const char *launch_root(void);
const char *rootp(const char *ms0_path);
/* Starts eboot with argv[0..argc). Looks for kernel_functions.prx in own_dir, then in
 * <root>/PSP/GAME/RetroArch. Only returns on failure (plain-language message in err). */
int launch_eboot(const char *own_dir, const char *eboot, const char *const *argv, int argc,
                 char *err, int errlen);
#endif
