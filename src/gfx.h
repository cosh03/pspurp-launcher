/* Tiny sceGu 2D layer: rects, gradients, textures, baked bitmap text. MIT. */
#ifndef PSPURP_GFX_H
#define PSPURP_GFX_H
#include <stdint.h>

#define SCR_W 480
#define SCR_H 272

typedef struct {
	uint32_t *pixels;  /* RGBA8888 (PSP ABGR word order), 16-byte aligned, written back */
	int w, h, stride;  /* stride in pixels (multiple of 4) */
	int tw, th;        /* power-of-two sizes for sceGuTexImage */
} Texture;

/* colours are 0xAABBGGRR (PSP native) */
#define RGBA(r, g, b, a) ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16) | ((uint32_t)(a) << 24))
#define HEX(rgb, a) RGBA(((rgb) >> 16) & 255, ((rgb) >> 8) & 255, (rgb) & 255, (a))

void gfx_init(void);
void gfx_term(void);
void gfx_resume(void);   /* after a sleep: display latched again */
void gfx_begin(uint32_t clear);
void gfx_end(void);             /* finish, sync, wait vblank, flip */

void gfx_rect(float x, float y, float w, float h, uint32_t c);
/* vertical gradient top colour -> bottom colour */
void gfx_vgrad(float x, float y, float w, float h, uint32_t top, uint32_t bottom);
void gfx_hgrad(float x, float y, float w, float h, uint32_t left, uint32_t right);
/* draws tex (whole) into the rect; tint multiplies (0xFFFFFFFF = as is) */
void gfx_tex(const Texture *t, float x, float y, float w, float h, uint32_t tint, int linear);
void gfx_tex_sub(const Texture *t, int u, int v, int uw, int vh, float x, float y, float w, float h, uint32_t tint, int linear);
/* pixel-art rounded rectangle: 1-bit staircase corners of radius r */
void gfx_rrect(float x, float y, float w, float h, int r, uint32_t c);
/* pixel frame: t px border c, inner fill (alpha 0 = none), hard shadow offset sh (0 = none) */
void gfx_frame(float x, float y, float w, float h, int t, uint32_t c, uint32_t fill, int sh, uint32_t shadow);

int tex_alloc(Texture *t, int w, int h);
void tex_free(Texture *t);
void tex_flush(Texture *t);  /* write back the data cache after the CPU wrote pixels */

/* text: face index from font_data.h; returns the advance width in pixels */
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };
float text_width(int face, const char *utf8);
int text_line_height(int face);
int text_ascent(int face);
float gfx_text(int face, float x, float y_baseline, const char *utf8, uint32_t c, int align);
/* fits text into max_w (adds an ellipsis); writes into out */
const char *text_fit(int face, const char *utf8, float max_w, char *out, int outlen);
/* word wrap: bytes of utf8 that fit max_w on one line, broken after the last space that fits (no space: at the
 * last whole character that fits); the whole length when it all fits */
int text_break(int face, const char *utf8, float max_w);

void gfx_scissor(int x, int y, int w, int h);
void gfx_scissor_off(void);

#endif
