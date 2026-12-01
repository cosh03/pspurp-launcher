/* Interface sounds: short 8-bit blips synthesised at start-up, played by one audio thread. MIT. */
#ifndef PSPURP_SFX_H
#define PSPURP_SFX_H
enum { SFX_MOVE, SFX_SELECT, SFX_BACK, SFX_FILTER, SFX_OPEN, SFX_CLOSE, SFX_ERROR, SFX_CONNECT, SFX_TOGGLE, SFX_COUNT };
int sfx_init(void);          /* builds the sounds, reserves a channel, starts the thread; <0 = no sound */
void sfx_shutdown(void);     /* stops the thread and frees the channel (before launching a game / USB) */
void sfx_play(int id);       /* never blocks; a new sound replaces the one playing */
void sfx_enable(int on);
/* pure synthesis (host-testable): writes up to max mono samples, returns the count */
int sfx_render(int id, short *out, int max);
#endif
