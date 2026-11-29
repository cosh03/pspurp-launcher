#ifndef PSPURP_LAUNCH_H
#define PSPURP_LAUNCH_H
int path_exists(const char *p);
/* Starts eboot with argv[0..argc). Looks for kernel_functions.prx in own_dir, then in
 * ms0:/PSP/GAME/RetroArch. Only returns on failure (plain-language message in err). */
int launch_eboot(const char *own_dir, const char *eboot, const char *const *argv, int argc,
                 char *err, int errlen);
#endif
