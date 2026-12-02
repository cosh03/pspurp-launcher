#ifndef PSPURP_COVERS_H
#define PSPURP_COVERS_H
#include "gfx.h"
#include "library.h"

#define COVER_W 144
#define COVER_H 80
#define COVER_SLOTS 12 /* 12 x 45 KB */

enum { COVER_NONE, COVER_LOADING, COVER_READY, COVER_FAILED };

void covers_init(const Library *lib, const char *library_dir);
void covers_shutdown(void);
void covers_frame(void);                     /* once per frame, before drawing */
const Texture *cover_get(int game, int *state, unsigned *age_ms); /* NULL unless ready; marks it used */
int cover_request(int game);                 /* queues a load if not cached (one at a time) */
int covers_busy(void);
void covers_retry_failed(void);   /* after a sleep */
#endif
