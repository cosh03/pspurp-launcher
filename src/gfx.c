/* Tiny sceGu 2D layer. MIT.
 * Real-hardware rules (learned the hard way on the PSP-1000):
 *  - the display list lives in UNCACHED memory (0x40000000 mirror), so the GE never reads stale
 *    commands or vertices that are still in the CPU data cache;
 *  - every texture the CPU writes is written back from the data cache before the GE reads it;
 *  - three screen buffers, each flip latched for the next vblank (pspurp_flip.c): no tearing, and a slow
 *    frame never waits for the display; gfx_end paces fast frames to one per vblank. */
#include <math.h>
#include "gfx.h"
#include "font_data.h"
#include "pspurp_flip.h"
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <malloc.h>
#include <string.h>

#define BUF_W 512
/* VRAM: three 512x272 RGBA8888 screen buffers (0x000000-0x198000); textures and the font atlas live in RAM */
#define FB_BYTES (BUF_W * SCR_H * 4)
static PspurpFlip flip;
static void *draw_buf;

static unsigned int __attribute__((aligned(64))) list_mem[64 * 1024];
static unsigned int *list; /* uncached view of list_mem */
static uint32_t __attribute__((aligned(16))) clut[256];

typedef struct { unsigned short u, v; uint32_t c; float x, y, z; } VtxTC;
typedef struct { uint32_t c; float x, y, z; } VtxC;
#define FMT_TC (GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
#define FMT_C (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

enum { TEX_NONE, TEX_FONT, TEX_RGBA };
static int bound;
static const void *bound_ptr;
static int bound_linear = -1;

void gfx_init(void) {
	sceKernelDcacheWritebackInvalidateRange(list_mem, sizeof list_mem);
	list = (unsigned int *)((uintptr_t)list_mem | 0x40000000);
	for (int i = 0; i < 256; i++) clut[i] = 0x00FFFFFFu | ((uint32_t)i << 24);
	sceKernelDcacheWritebackRange(clut, sizeof clut);
	sceKernelDcacheWritebackRange(font_atlas, sizeof font_atlas);

	sceGuInit();
	sceGuStart(GU_DIRECT, list);
	sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_W);
	sceGuDispBuffer(SCR_W, SCR_H, (void *)(BUF_W * SCR_H * 4), BUF_W);
	sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
	sceGuViewport(2048, 2048, SCR_W, SCR_H);
	sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuShadeModel(GU_SMOOTH);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	sceGuClearColor(0xFF000000);
	sceGuClear(GU_COLOR_BUFFER_BIT);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	void *bufs[3] = { (void *)0x04000000, (void *)(0x04000000 + FB_BYTES), (void *)(0x04000000 + 2 * FB_BYTES) };
	pspurp_flip_init(&flip, 3, bufs, BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888); /* shows the cleared buffer 0 */
}

void gfx_term(void) { sceGuTerm(); }

/* after a wake: the display is latched again from the last shown buffer (the vcount the flip logic keeps may
 * not match the display's any more) the next frame redraws everything */
void gfx_resume(void) {
	void *last = pspurp_flip_last(&flip);
	void *bufs[3] = { last, NULL, NULL };
	int k = 1;
	for (int i = 0; i < flip.n && k < 3; i++) if (flip.buf[i] != last) bufs[k++] = flip.buf[i];
	pspurp_flip_init(&flip, 3, bufs, BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888);
}

void gfx_begin(uint32_t clear) {
	draw_buf = pspurp_flip_next_draw(&flip);
	sceGuStart(GU_DIRECT, list);
	sceGuDrawBufferList(GU_PSM_8888, pspurp_flip_vram_off(draw_buf), BUF_W);
	sceGuClearColor(clear);
	sceGuClear(GU_COLOR_BUFFER_BIT);
	bound = TEX_NONE;
	bound_ptr = NULL;
	bound_linear = -1;
	sceGuDisable(GU_TEXTURE_2D);
}

void gfx_end(void) {
	sceGuFinish();
	sceGuSync(0, 0);
	pspurp_flip_present(&flip, draw_buf);
	pspurp_flip_pace(&flip);   /* the menu's frame clock: at most one frame per vblank, a slow one never waits */
}

static void untextured(void) {
	if (bound != TEX_NONE) {
		sceGuDisable(GU_TEXTURE_2D);
		bound = TEX_NONE;
	}
}

static void filter(int linear) {
	if (bound_linear != linear) {
		sceGuTexFilter(linear ? GU_LINEAR : GU_NEAREST, linear ? GU_LINEAR : GU_NEAREST);
		bound_linear = linear;
	}
}

static void bind_font(void) {
	if (bound == TEX_FONT) return;
	sceGuEnable(GU_TEXTURE_2D);
	sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
	sceGuClutLoad(256 / 8, clut);
	sceGuTexMode(GU_PSM_T8, 0, 0, 0);
	sceGuTexImage(0, FONT_ATLAS_W, FONT_ATLAS_H, FONT_ATLAS_W, font_atlas);
	filter(0);   /* 1-bit pixel glyphs: always nearest, even right after a linearly scaled cover */
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
	sceGuTexWrap(GU_CLAMP, GU_CLAMP);
	sceGuTexFlush();
	bound_linear = -1;
	filter(0);
	bound = TEX_FONT;
	bound_ptr = font_atlas;
}

static void bind_rgba(const Texture *t, int linear) {
	if (bound != TEX_RGBA || bound_ptr != t->pixels) {
		sceGuEnable(GU_TEXTURE_2D);
		sceGuTexMode(GU_PSM_8888, 0, 0, 0);
		sceGuTexImage(0, t->tw, t->th, t->stride, t->pixels);
		sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
		sceGuTexWrap(GU_CLAMP, GU_CLAMP);
		sceGuTexFlush();
		bound = TEX_RGBA;
		bound_ptr = t->pixels;
		bound_linear = -1;
	}
	filter(linear);
}

void gfx_rect(float x, float y, float w, float h, uint32_t c) {
	if (w <= 0 || h <= 0) return;
	untextured();
	VtxC *v = sceGuGetMemory(2 * sizeof(VtxC));
	v[0].c = c; v[0].x = x; v[0].y = y; v[0].z = 0;
	v[1].c = c; v[1].x = x + w; v[1].y = y + h; v[1].z = 0;
	sceGuDrawArray(GU_SPRITES, FMT_C, 2, 0, v);
}

static void quad4(float x, float y, float w, float h, uint32_t c00, uint32_t c10, uint32_t c01, uint32_t c11) {
	untextured();
	VtxC *v = sceGuGetMemory(4 * sizeof(VtxC));
	v[0].c = c00; v[0].x = x; v[0].y = y; v[0].z = 0;
	v[1].c = c10; v[1].x = x + w; v[1].y = y; v[1].z = 0;
	v[2].c = c01; v[2].x = x; v[2].y = y + h; v[2].z = 0;
	v[3].c = c11; v[3].x = x + w; v[3].y = y + h; v[3].z = 0;
	sceGuDrawArray(GU_TRIANGLE_STRIP, FMT_C, 4, 0, v);
}

void gfx_vgrad(float x, float y, float w, float h, uint32_t top, uint32_t bottom) {
	if (w > 0 && h > 0) quad4(x, y, w, h, top, top, bottom, bottom);
}

void gfx_hgrad(float x, float y, float w, float h, uint32_t left, uint32_t right) {
	if (w > 0 && h > 0) quad4(x, y, w, h, left, right, left, right);
}

void gfx_tex_sub(const Texture *t, int u, int v0, int uw, int vh, float x, float y, float w, float h, uint32_t tint, int linear) {
	if (!t || !t->pixels || w <= 0 || h <= 0) return;
	bind_rgba(t, linear);
	VtxTC *v = sceGuGetMemory(2 * sizeof(VtxTC));
	v[0].u = u; v[0].v = v0; v[0].c = tint; v[0].x = x; v[0].y = y; v[0].z = 0;
	v[1].u = u + uw; v[1].v = v0 + vh; v[1].c = tint; v[1].x = x + w; v[1].y = y + h; v[1].z = 0;
	sceGuDrawArray(GU_SPRITES, FMT_TC, 2, 0, v);
}

void gfx_tex(const Texture *t, float x, float y, float w, float h, uint32_t tint, int linear) {
	if (t) gfx_tex_sub(t, 0, 0, t->w, t->h, x, y, w, h, tint, linear);
}

/* one textured sprite from the font atlas */
static void atlas_sprite(VtxTC *v, int u, int vv, int uw, int vh, float x, float y, float w, float h, uint32_t c) {
	v[0].u = u; v[0].v = vv; v[0].c = c; v[0].x = x; v[0].y = y; v[0].z = 0;
	v[1].u = u + uw; v[1].v = vv + vh; v[1].c = c; v[1].x = x + w; v[1].y = y + h; v[1].z = 0;
}

/* pixel-art rounded rectangle (PSPURP pixel theme): the corners are a 1-bit staircase of a circle of
 * radius r, one rect per corner row; no anti-aliasing, so it stays crisp like the rest of the UI. */
void gfx_rrect(float x, float y, float w, float h, int r, uint32_t c) {
	if (w <= 0 || h <= 0) return;
	if (r > w / 2) r = (int)(w / 2);
	if (r > h / 2) r = (int)(h / 2);
	if (r < 2) { gfx_rect(x, y, w, h, c); return; }
	x = (int)(x + 0.5f); y = (int)(y + 0.5f); w = (int)(w + 0.5f); h = (int)(h + 0.5f);
	for (int j = 0; j < r; j++) {
		float dy = r - j - 0.5f;
		int in = r - (int)(sqrtf((float)r * r - dy * dy) + 0.5f);
		gfx_rect(x + in, y + j, w - 2 * in, 1, c);
		gfx_rect(x + in, y + h - 1 - j, w - 2 * in, 1, c);
	}
	gfx_rect(x, y + r, w, h - 2 * r, c);
}

/* pixel frame: t px border in c, filled with fill (alpha 0 = hollow), optional hard shadow offset sh */
void gfx_frame(float x, float y, float w, float h, int t, uint32_t c, uint32_t fill, int sh, uint32_t shadow) {
	if (w <= 0 || h <= 0) return;
	x = (int)(x + 0.5f); y = (int)(y + 0.5f); w = (int)(w + 0.5f); h = (int)(h + 0.5f);
	if (sh) gfx_rect(x + sh, y + sh, w, h, shadow);
	if (fill >> 24) gfx_rect(x + t, y + t, w - 2 * t, h - 2 * t, fill);
	gfx_rect(x, y, w, t, c);
	gfx_rect(x, y + h - t, w, t, c);
	gfx_rect(x, y + t, t, h - 2 * t, c);
	gfx_rect(x + w - t, y + t, t, h - 2 * t, c);
}

int tex_alloc(Texture *t, int w, int h) {
	memset(t, 0, sizeof *t);
	t->w = w; t->h = h;
	t->stride = (w + 3) & ~3;
	t->tw = 1; while (t->tw < w) t->tw <<= 1;
	t->th = 1; while (t->th < h) t->th <<= 1;
	t->pixels = memalign(64, t->stride * h * 4);
	return t->pixels ? 0 : -1;
}

void tex_free(Texture *t) {
	free(t->pixels);
	t->pixels = NULL;
}

void tex_flush(Texture *t) {
	if (t->pixels) sceKernelDcacheWritebackRange(t->pixels, t->stride * t->h * 4);
}

/* this pspsdk's sceGuScissor takes width and height (end = x + w - 1; older SDKs took the end corner) */
void gfx_scissor(int x, int y, int w, int h) { sceGuScissor(x, y, w, h); }
void gfx_scissor_off(void) { sceGuScissor(0, 0, SCR_W, SCR_H); }

/* ---- text ---- */

static const FontGlyph *glyph(int face, unsigned cp) {
	const FontFace *f = &font_faces[face];
	if (cp >= 32 && cp < 256) return &f->g[cp - 32];
	for (int i = 0; i < FONT_EXTRAS; i++)
		if (font_extras[i] == cp) return &f->g[224 + i];
	return &f->g['?' - 32];
}

static unsigned utf8_next(const char **ps) {
	const unsigned char *s = (const unsigned char *)*ps;
	unsigned c = *s++;
	if (c >= 0xC0 && c < 0xE0 && (s[0] & 0xC0) == 0x80) { c = ((c & 0x1F) << 6) | (s[0] & 0x3F); s += 1; }
	else if (c >= 0xE0 && c < 0xF0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80) {
		c = ((c & 0x0F) << 12) | ((s[0] & 0x3F) << 6) | (s[1] & 0x3F); s += 2;
	} else if (c >= 0xF0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
		c = '?'; s += 3;
	} else if (c >= 0x80) c = '?';
	*ps = (const char *)s;
	return c;
}

float text_width(int face, const char *s) {
	int adv8 = 0;
	while (*s && *s != '\n') adv8 += glyph(face, utf8_next(&s))->adv8;
	return adv8 / 8.0f;
}

int text_line_height(int face) { return font_faces[face].ascent + font_faces[face].descent; }
int text_ascent(int face) { return font_faces[face].ascent; }

float gfx_text(int face, float x, float y, const char *s, uint32_t c, int align) {
	if (!s || !*s) return 0;
	float w = text_width(face, s);
	if (align == ALIGN_CENTER) x -= w / 2;
	else if (align == ALIGN_RIGHT) x -= w;
	int n = 0;
	for (const char *p = s; *p && *p != '\n';) {
		const FontGlyph *g = glyph(face, utf8_next(&p));
		if (g->w) n++;
	}
	if (!n) return w;
	bind_font();
	VtxTC *v = sceGuGetMemory(2 * n * sizeof(VtxTC)), *o = v;
	int pen8 = (int)(x * 8 + 0.5f);
	int yb = (int)(y + 0.5f);
	while (*s && *s != '\n') {
		const FontGlyph *g = glyph(face, utf8_next(&s));
		if (g->w) {
			int gx = (pen8 + 4) / 8 + g->ox; /* snap each glyph to a whole pixel: crisp on the LCD */
			atlas_sprite(o, g->x, g->y, g->w, g->h, gx, yb + g->oy, g->w, g->h, c);
			o += 2;
		}
		pen8 += g->adv8;
	}
	sceGuDrawArray(GU_SPRITES, FMT_TC, 2 * n, 0, v);
	return w;
}

const char *text_fit(int face, const char *s, float max_w, char *out, int outlen) {
	if (text_width(face, s) <= max_w) return s;
	const char *ell = "\xE2\x80\xA6";
	float ew = text_width(face, ell);
	int adv8 = 0, cut = 0;
	const char *p = s;
	while (*p) {
		const char *q = p;
		int a = glyph(face, utf8_next(&q))->adv8;
		if ((adv8 + a) / 8.0f + ew > max_w) break;
		adv8 += a;
		p = q;
	}
	cut = (int)(p - s);
	while (cut > 0 && s[cut - 1] == ' ') cut--;
	if (cut > outlen - 4) cut = outlen - 4;
	memcpy(out, s, cut);
	memcpy(out + cut, ell, 4);
	return out;
}

int text_break(int face, const char *s, float max_w) {
	int adv8 = 0, sp = -1;
	const char *p = s;
	while (*p) {
		const char *q = p;
		unsigned c = utf8_next(&q);
		int a = glyph(face, c)->adv8;
		if ((adv8 + a) / 8.0f > max_w) {
			if (c == ' ') return (int)(p - s);
			return sp > 0 ? sp : p > s ? (int)(p - s) : (int)(q - s);
		}
		if (c == ' ') sp = (int)(p - s);
		adv8 += a;
		p = q;
	}
	return (int)(p - s);
}

/* one sprite from the font atlas (button glyphs) */
void gfx_atlas(int u, int v, int w, int h, float x, float y, uint32_t c) {
	bind_font();
	VtxTC *vx = sceGuGetMemory(2 * sizeof(VtxTC));
	atlas_sprite(vx, u, v, w, h, (int)(x + 0.5f), (int)(y + 0.5f), w, h, c);
	sceGuDrawArray(GU_SPRITES, FMT_TC, 2, 0, vx);
}
