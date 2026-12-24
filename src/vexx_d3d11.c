/*
 * Direct3D 11 render back end (see xboxrecomp/src/kernel/nv2a_backend.h).
 *
 * The pushbuffer executor decodes the title's GPU commands, runs its vertex
 * programs and clips; this file draws the resulting triangles. Each register
 * combiner setup becomes one generated pixel shader that does the arithmetic
 * of nv2a_rc_eval(), so the software rasteriser is the reference picture:
 * run with VEXX_RENDERER=software to compare.
 *
 * Every colour and depth surface is a texture with room for SURF_W x SURF_H
 * guest pixels, holding the guest surface in its top left corner, so any
 * colour surface pairs with any depth surface. VEXX_HEIGHT=1080 draws the
 * 480 lines of the title as 1080: the textures grow by s_scale and everything
 * else stays in guest pixels.
 *
 * At the flip the finished surface goes to a swap chain on the toolkit's
 * window. Guest memory gets a copy in the Xbox's resolution only for frame
 * dumps (RECOMP_FB_DUMP) and when there is no swap chain.
 */
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d3dcompiler.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../xboxrecomp/src/kernel/nv2a_backend.h"
#include "vexx_d3d11.h"

extern ptrdiff_t xbox_GetMemoryOffset(void);
extern void *xbox_FramebufferWindowTake(void);

#define SURF_W 1280
#define SURF_H 1024
#define SURF_HASHED 4096                /* bytes, see surface_texture() */
#define VB_VERTS 131070u                /* a multiple of 3 */

#define RELEASE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

static ID3D11Device *s_dev;
static ID3D11DeviceContext *s_ctx;
static ID3D11VertexShader *s_vs;
static ID3D11InputLayout *s_layout;
static ID3D11Buffer *s_vb, *s_vs_cb, *s_ps_cb;
static uint32_t s_vb_used;
static float s_scale = 1.0f;            /* texture pixels per guest pixel */
static float s_vs_last[4];              /* what s_vs_cb holds */
static ID3D11PixelShader *s_blit_ps;
static ID3D11SamplerState *s_blit_smp;
static ID3D11BlendState *s_blit_blend;          /* NULL: copy */
static ID3D11PixelShader *s_blit_with;          /* NULL: s_blit_ps */
static ID3D11PixelShader *s_fxaa_ps, *s_sharp_ps;
static ID3D11Texture2D *s_aa;                   /* the frame after FXAA, as big as a surface */
static ID3D11ShaderResourceView *s_aa_srv;
static ID3D11RenderTargetView *s_aa_rtv;
static int s_fxaa, s_vsync;
static UINT s_aniso = 1;                        /* 1 is off */
static uint32_t s_frame;

/* VEXX_GPU_STATS=1: where a frame's time goes, once a second. */
static struct { int on; int64_t freq, start, draw, sync; uint64_t cpu; uint32_t flips, draws, verts; } s_stat;

static int64_t ticks(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

static void print_stats(void)
{
    int64_t now = ticks();
    double n, ms;
    FILETIME a, b, kernel, user;
    uint64_t cpu;

    s_stat.flips++;
    if (now - s_stat.start < s_stat.freq)
        return;
    n = s_stat.flips;
    ms = 1000.0 / (double)s_stat.freq / n;
    GetThreadTimes(GetCurrentThread(), &a, &b, &kernel, &user);
    cpu = (((uint64_t)kernel.dwHighDateTime + user.dwHighDateTime) << 32)
        + kernel.dwLowDateTime + user.dwLowDateTime;        /* 100 ns units */
    fprintf(stderr, "[STAT] frame %.1f ms: GPU thread busy %.1f, of it draw calls %.1f, showing it %.1f"
                    " | %.0f draws, %.0f vertices\n",
            (double)(now - s_stat.start) * ms, (double)(cpu - s_stat.cpu) / 1e4 / n,
            (double)s_stat.draw * ms, (double)s_stat.sync * ms,
            s_stat.draws / n, s_stat.verts / n);
    s_stat.cpu = cpu;
    s_stat.draw = s_stat.sync = 0;
    s_stat.flips = s_stat.draws = s_stat.verts = 0;
    s_stat.start = now;
}

static const uint8_t *guest(uint32_t va)
{
    return (const uint8_t *)xbox_GetMemoryOffset() + va;
}

static void complain_once(uint32_t *seen, uint32_t bit, const char *what, uint32_t v)
{
    if (*seen & (1u << (bit & 31)))
        return;
    *seen |= 1u << (bit & 31);
    fprintf(stderr, "[D3D11] not supported: %s 0x%X\n", what, v);
}

/* ---- Surfaces ----------------------------------------------------------- */

typedef struct {
    uint32_t va, bpp;
    uint64_t mem;               /* hash of the guest bytes underneath */
    ID3D11Texture2D *tex;
    ID3D11RenderTargetView *rtv;
    ID3D11ShaderResourceView *srv;
} ColorSurf;

typedef struct {
    uint32_t va;
    ID3D11Texture2D *tex;
    ID3D11DepthStencilView *dsv;
    ID3D11ShaderResourceView *srv;
} DepthSurf;

static ColorSurf s_color[16];
static DepthSurf s_depth[8];
static ID3D11Texture2D *s_staging, *s_scratch, *s_native;      /* staging, native: guest resolution */
static ID3D11ShaderResourceView *s_scratch_srv, *s_native_srv;
static ID3D11RenderTargetView *s_native_rtv;

/* The surface the next flip shows: the largest one drawn into since the last,
 * the rule the executor's note_drawn() uses to pick what it presents. */
static struct { ColorSurf *c; Nv2aSurface s; } s_shown;
static struct { ColorSurf *c; Nv2aSurface s; } s_last;          /* what the last flip showed */

static ID3D11Texture2D *make_tex(float scale, DXGI_FORMAT fmt, UINT bind, D3D11_USAGE usage, UINT cpu)
{
    D3D11_TEXTURE2D_DESC d = { (UINT)lrintf(SURF_W * scale), (UINT)lrintf(SURF_H * scale), 1, 1, fmt, { 1, 0 }, usage, bind, cpu, 0 };
    ID3D11Texture2D *t = NULL;
    ID3D11Device_CreateTexture2D(s_dev, &d, NULL, &t);
    return t;
}

static ColorSurf *find_color(uint32_t va)
{
    int i;
    for (i = 0; i < 16; i++)
        if (s_color[i].tex && s_color[i].va == va)
            return &s_color[i];
    return NULL;
}

static uint64_t hash_bytes(uint64_t h, const uint8_t *p, size_t n);

static void update_cb(ID3D11Buffer *cb, void *last, const void *now, size_t size);

/* Room for n vertices, to be unmapped and then drawn from s_vb_used. */
static Nv2aVshOutput *map_verts(uint32_t n)
{
    D3D11_MAPPED_SUBRESOURCE m;
    D3D11_MAP how = D3D11_MAP_WRITE_NO_OVERWRITE;

    if (s_vb_used + n > VB_VERTS) {
        s_vb_used = 0;
        how = D3D11_MAP_WRITE_DISCARD;
    }
    if (FAILED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)s_vb, 0, how, 0, &m)))
        return NULL;
    return (Nv2aVshOutput *)m.pData + s_vb_used;
}

static void set_viewport(float x, float y, float w, float h)
{
    D3D11_VIEWPORT vp = { x, y, w, h, 0, 1 };
    ID3D11DeviceContext_RSSetViewports(s_ctx, 1, &vp);
}

/* The top left w x h guest pixels of a surface texture, filtered into a
 * rectangle of a target. Leaves only the viewport as draw_batch() needs it. */
static void blit(ID3D11ShaderResourceView *from, float w, float h,
                 ID3D11RenderTargetView *to, float dx, float dy, float dw, float dh)
{
    static const float corner[6][2] = { {0,0}, {1,0}, {0,1}, {0,1}, {1,0}, {1,1} };
    const float k[4] = { 2.0f, -2.0f, 1.0f, 0.0f };         /* positions 0..1 */
    ID3D11ShaderResourceView *none[4] = { 0 };
    Nv2aVshOutput *v;
    int i;

    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 4, none);
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 1, &to, NULL);
    ID3D11DeviceContext_OMSetBlendState(s_ctx, s_blit_blend, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(s_ctx, NULL, 0);
    ID3D11DeviceContext_RSSetState(s_ctx, NULL);
    ID3D11DeviceContext_PSSetShader(s_ctx, s_blit_with ? s_blit_with : s_blit_ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &from);
    ID3D11DeviceContext_PSSetSamplers(s_ctx, 0, 1, &s_blit_smp);
    set_viewport(dx, dy, dw, dh);
    update_cb(s_vs_cb, s_vs_last, k, sizeof k);
    v = map_verts(6);
    if (v) {
        memset(v, 0, 6 * sizeof *v);
        for (i = 0; i < 6; i++) {
            v[i].pos[0] = corner[i][0];
            v[i].pos[1] = corner[i][1];
            v[i].pos[3] = 1.0f;
            v[i].tex[0][0] = corner[i][0] * w / SURF_W;
            v[i].tex[0][1] = corner[i][1] * h / SURF_H;
            v[i].tex[0][2] = s_scale;   /* texels to one pixel of the console, for k_sharp */
        }
        ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_vb, 0);
        ID3D11DeviceContext_Draw(s_ctx, 6, s_vb_used);
        s_vb_used += 6;
    }
    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, none);
    set_viewport(0, 0, SURF_W * s_scale, SURF_H * s_scale);
}

static ColorSurf *get_color(const Nv2aSurface *s)
{
    static int next;
    static uint32_t seen;
    ColorSurf *c = find_color(s->color_va);

    if (c)
        return c;
    if (s->bytes_per_pixel != 4 && s->bytes_per_pixel != 2) {
        complain_once(&seen, s->bytes_per_pixel, "colour surface bytes per pixel", s->bytes_per_pixel);
        return NULL;
    }
    c = &s_color[next++ & 15];
    if (s_shown.c == c)
        s_shown.c = NULL;
    if (s_last.c == c)
        s_last.c = NULL;
    RELEASE(c->rtv); RELEASE(c->srv); RELEASE(c->tex);
    c->va = s->color_va;
    c->bpp = s->bytes_per_pixel;
    c->mem = hash_bytes(1, guest(c->va), SURF_HASHED);
    c->tex = make_tex(s_scale, DXGI_FORMAT_B8G8R8A8_UNORM,
                      D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0);
    if (!c->tex)
        return NULL;
    ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)c->tex, NULL, &c->rtv);
    ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)c->tex, NULL, &c->srv);
    if (c->bpp == 4) {  /* what the title left in memory is the first content */
        uint32_t w = s->pitch / 4 < SURF_W ? s->pitch / 4 : SURF_W;
        uint32_t h = s->clip_y + s->height < SURF_H ? s->clip_y + s->height : SURF_H;
        D3D11_BOX b = { 0, 0, 0, w, h, 1 };
        ID3D11DeviceContext_UpdateSubresource(s_ctx, (ID3D11Resource *)s_native, 0, &b,
                                              guest(s->color_va), s->pitch, 0);
        blit(s_native_srv, (float)w, (float)h, c->rtv, 0, 0, (float)w * s_scale, (float)h * s_scale);
    }
    return c;
}

static DepthSurf *get_depth(uint32_t va)
{
    static int next;
    DepthSurf *d;
    int i;

    if (!va)
        return NULL;
    for (i = 0; i < 8; i++)
        if (s_depth[i].tex && s_depth[i].va == va)
            return &s_depth[i];
    d = &s_depth[next++ & 7];
    RELEASE(d->dsv); RELEASE(d->srv); RELEASE(d->tex);
    d->va = va;
    d->tex = make_tex(s_scale, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE,
                      D3D11_USAGE_DEFAULT, 0);
    if (!d->tex)
        return NULL;
    {
        D3D11_DEPTH_STENCIL_VIEW_DESC dv = { .Format = DXGI_FORMAT_D24_UNORM_S8_UINT,
                                             .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D };
        D3D11_SHADER_RESOURCE_VIEW_DESC sv = { .Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
                                               .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                               .Texture2D = { 0, 1 } };
        ID3D11Device_CreateDepthStencilView(s_dev, (ID3D11Resource *)d->tex, &dv, &d->dsv);
        ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)d->tex, &sv, &d->srv);
    }
    ID3D11DeviceContext_ClearDepthStencilView(s_ctx, d->dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
    return d;
}

static void note_shown(ColorSurf *c, const Nv2aSurface *s)
{
    if (s_shown.c && s->width * s->height < s_shown.s.width * s_shown.s.height)
        return;
    s_shown.c = c;
    s_shown.s = *s;
}

/* ---- Textures ----------------------------------------------------------- */

typedef struct TexEntry {
    struct TexEntry *next;
    Nv2aTexture t;              /* only the fields that decide the texels */
    uint64_t hash;
    uint32_t checked, used;     /* frames */
    ID3D11ShaderResourceView *srv;
} TexEntry;

static TexEntry *s_tex[1024];

static uint32_t dxt_block(uint32_t fmt)
{
    return fmt == 0x0C ? 8 : (fmt == 0x0E || fmt == 0x0F) ? 16 : 0;
}

/* Bytes per texel of the formats that are not DXT, 0 if it is not read. The
 * codes are the ones sample_tex() in nv2a_pb_exec.c decodes. */
static uint32_t texel_bytes(uint32_t fmt)
{
    switch (fmt) {
    case 0x00: case 0x01: case 0x0B: case 0x13: case 0x19: case 0x1B: case 0x1F:
        return 1;
    case 0x02: case 0x03: case 0x04: case 0x05: case 0x10: case 0x11: case 0x1C: case 0x1D:
    case 0x17: case 0x24: case 0x25: case 0x28:
        return 2;
    case 0x06: case 0x07: case 0x12: case 0x1E: case 0x3F: case 0x40: case 0x41:
        return 4;
    default:
        return 0;
    }
}

static uint32_t level_bytes(const Nv2aTexture *t, uint32_t w, uint32_t h)
{
    uint32_t b = dxt_block(t->color);
    if (b)
        return ((w + 3) / 4) * ((h + 3) / 4) * b;
    if (t->normalised)
        return w * h * texel_bytes(t->color);
    return t->pitch * h;
}

static uint64_t hash_bytes(uint64_t h, const uint8_t *p, size_t n)
{
    uint64_t w;
    for (; n >= 8; n -= 8, p += 8) {
        memcpy(&w, p, 8);
        h = (h ^ w) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 32;
    }
    for (; n; n--)
        h = (h ^ *p++) * 0x100000001B3ull;
    return h;
}

static uint32_t mip_count(const Nv2aTexture *t)
{
    uint32_t n = 1, m = t->width > t->height ? t->width : t->height;
    while (m > 1 && n < t->levels) {
        m >>= 1;
        n++;
    }
    return n;
}

static uint64_t tex_hash(const Nv2aTexture *t)
{
    uint32_t i, n = mip_count(t), total = 0;
    uint64_t h;
    for (i = 0; i < n; i++)
        total += level_bytes(t, t->width >> i ? t->width >> i : 1, t->height >> i ? t->height >> i : 1);
    h = hash_bytes(1, guest(t->offset), total);
    return t->color == 0x0B ? hash_bytes(h, guest(t->palette), 1024) : h;
}

static ID3D11ShaderResourceView *tex_create(const Nv2aTexture *t)
{
    uint32_t block = dxt_block(t->color), n = mip_count(t), i;
    D3D11_TEXTURE2D_DESC d = { t->width, t->height, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 },
                               D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    D3D11_SUBRESOURCE_DATA init[16];
    uint32_t *px[16] = { 0 };
    Nv2aTexture lv = *t;
    ID3D11Texture2D *tex = NULL;
    ID3D11ShaderResourceView *srv = NULL;
    int ok = 1;

    if (n > 16)
        n = 16;
    d.MipLevels = n;
    if (block && !(t->width & 3) && !(t->height & 3))
        d.Format = t->color == 0x0C ? DXGI_FORMAT_BC1_UNORM
                 : t->color == 0x0E ? DXGI_FORMAT_BC2_UNORM : DXGI_FORMAT_BC3_UNORM;
    /* shortcut: G8B8 is always read signed, as V8U8 bump maps need; look at
     * the signed bits of SET_TEXTURE_FILTER if a title uses it as a colour. */
    if (t->color == 0x28 || t->color == 0x17)
        d.Format = DXGI_FORMAT_R8G8B8A8_SNORM;
    for (i = 0; i < n && ok; i++) {
        uint32_t bytes = level_bytes(&lv, lv.width, lv.height);
        memset(&init[i], 0, sizeof init[i]);
        if (block && d.Format != DXGI_FORMAT_B8G8R8A8_UNORM) {
            init[i].pSysMem = guest(lv.offset);
            init[i].SysMemPitch = (lv.width + 3) / 4 * block;
        } else {
            px[i] = (uint32_t *)malloc((size_t)lv.width * lv.height * 4);
            ok = px[i] && nv2a_backend_decode_texture(&lv, px[i]);
            init[i].pSysMem = px[i];
            init[i].SysMemPitch = lv.width * 4;
        }
        lv.offset += bytes;
        lv.width = lv.width > 1 ? lv.width >> 1 : 1;
        lv.height = lv.height > 1 ? lv.height >> 1 : 1;
    }
    if (ok && SUCCEEDED(ID3D11Device_CreateTexture2D(s_dev, &d, init, &tex)))
        ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)tex, NULL, &srv);
    RELEASE(tex);
    for (i = 0; i < n; i++)
        free(px[i]);
    return srv;
}

/* NULL: the format is not read, and the stage samples white as in software.
 * shortcut: the texels are compared once a frame, so a texture rewritten
 * between two draws of one frame shows its old content in the second. */
static ID3D11ShaderResourceView *get_texture(const Nv2aTexture *in)
{
    static uint32_t seen_fmt[8], seen_cube;
    TexEntry *e, **bucket;
    Nv2aTexture t;

    if (in->cube)
        complain_once(&seen_cube, 0, "cube map, format", in->color);
    if (in->cube || !(dxt_block(in->color) || texel_bytes(in->color))
        || in->width > 4096 || in->height > 4096) {
        complain_once(&seen_fmt[(in->color >> 5) & 7], in->color, "texture format", in->color);
        return NULL;
    }
    memset(&t, 0, sizeof t);
    t.offset = in->offset; t.width = in->width; t.height = in->height;
    t.color = in->color; t.levels = in->levels;
    t.normalised = in->normalised;
    t.pitch = in->normalised ? 0 : in->pitch;
    t.palette = in->color == 0x0B ? in->palette : 0;
    bucket = &s_tex[((t.offset >> 7) ^ (t.offset >> 17) ^ t.width ^ t.color) & 1023];
    for (e = *bucket; e; e = e->next)
        if (!memcmp(&e->t, &t, sizeof t))
            break;
    if (!e) {
        e = (TexEntry *)calloc(1, sizeof *e);
        if (!e)
            return NULL;
        e->t = t;
        e->next = *bucket;
        *bucket = e;
    }
    e->used = s_frame;
    if (!e->srv || e->checked != s_frame) {
        uint64_t h = tex_hash(&t);
        if (!e->srv || h != e->hash) {
            RELEASE(e->srv);
            e->srv = tex_create(&t);
            e->hash = h;
        }
        e->checked = s_frame;
    }
    return e->srv;
}

static void drop_old_textures(void)
{
    int i;
    for (i = 0; i < 1024; i++) {
        TexEntry **p = &s_tex[i];
        while (*p) {
            TexEntry *e = *p;
            if (s_frame - e->used > 600) {
                *p = e->next;
                RELEASE(e->srv);
                free(e);
            } else {
                p = &e->next;
            }
        }
    }
}

/* The surface a texture reads, when the title samples what it drew. Surfaces
 * stay on the GPU, so the guest bytes under one change only when the title
 * reuses the memory for something else; then the surface is dropped. */
static ColorSurf *surface_texture(const Nv2aTexture *t)
{
    ColorSurf *c = find_color(t->offset);

    if (!c || texel_bytes(t->color) != c->bpp || t->color == 0x24 || t->color == 0x25)
        return NULL;
    if (hash_bytes(1, guest(c->va), SURF_HASHED) == c->mem)
        return c;
    if (s_shown.c == c)
        s_shown.c = NULL;
    RELEASE(c->rtv); RELEASE(c->srv); RELEASE(c->tex);
    return NULL;
}

static int depth_format(uint32_t fmt)
{
    return fmt == 0x2A || fmt == 0x2E || fmt == 0x2C || fmt == 0x30;
}

static DepthSurf *depth_texture(const Nv2aTexture *t)
{
    static uint32_t seen;
    int i;
    for (i = 0; i < 8; i++)
        if (s_depth[i].tex && s_depth[i].va == t->offset)
            return &s_depth[i];
    complain_once(&seen, 0, "depth texture that is not a depth surface, format", t->color);
    return NULL;
}

/* ---- Pixel shaders ------------------------------------------------------ */

/* Everything a generated shader depends on; constants go in PsConst. */
typedef struct {
    uint32_t rc;                        /* 0: no combiners, texture x diffuse */
    uint32_t color_icw[8], alpha_icw[8], color_ocw[8], alpha_ocw[8];
    uint32_t final0, final1, control, stage_program;
    uint32_t alpha_func;                /* 0: no alpha test */
    uint32_t clip_planes;
    uint32_t stage_tex;                 /* bit per stage with a texture bound */
    uint32_t stage_opaque;              /* ...whose alpha reads 1 */
    uint32_t stage_surface;             /* ...that is part of a surface texture */
    uint32_t stage_wrap;                /* two bits: such a stage wraps in u, v */
    uint32_t stage_shadow;              /* ...that is a depth surface to compare */
    uint32_t stage_border;              /* ...with a border, lit or not by scale.w */
    uint32_t stage_input;               /* which stage a bump stage reads */
} PsKey;

typedef struct {
    float c0[8][4], c1[8][4];
    float fc0[4], fc1[4], fog[4];
    float scale[4][4];                  /* coordinates to 0..1; depth to 0..1 */
    float limit[4][4];                  /* stage_surface: first and last texel centre */
    float bump[4][4];
    float alpha_ref[4];
} PsConst;

typedef struct { PsKey key; ID3D11PixelShader *ps; } PsEntry;
static PsEntry s_ps[2048];

static char s_src[32768];
static size_t s_len;

static void emit(const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(s_src + s_len, sizeof s_src - s_len, fmt, ap);
    va_end(ap);
    if (n > 0 && s_len + (size_t)n < sizeof s_src)
        s_len += (size_t)n;
}

/* map_in() of nv2a_combiner.c applied to a register, as HLSL text. */
static const char *in_text(uint32_t byte, int alpha)
{
    static const char *const map[8] = {
        "max(%s,0)", "(1-saturate(%s))", "(2*max(%s,0)-1)", "(1-2*max(%s,0))",
        "(max(%s,0)-0.5)", "(0.5-max(%s,0))", "(%s)", "(-%s)",
    };
    static char buf[8][48];
    static int next;
    char reg[16], *out = buf[next++ & 7];

    snprintf(reg, sizeof reg, "R[%u].%s", byte & 15u,
             alpha ? (byte & 0x10 ? "a" : "b") : (byte & 0x10 ? "aaa" : "rgb"));
    snprintf(out, sizeof buf[0], map[(byte >> 5) & 7], reg);
    return out;
}

/* map_out(): scale and bias, then the [-1,1] clamp. */
static const char *out_text(uint32_t flags)
{
    switch (flags & 0x38) {
    case 0x08: return "clamp((%s)-0.5,-1,1)";
    case 0x10: return "clamp((%s)*2,-1,1)";
    case 0x18: return "clamp(((%s)-0.5)*2,-1,1)";
    case 0x20: return "clamp((%s)*4,-1,1)";
    case 0x30: return "clamp((%s)*0.5,-1,1)";
    default:   return "clamp(%s,-1,1)";
    }
}

static void emit_out(const char *type, const char *name, uint32_t flags, const char *expr)
{
    emit("%s %s=", type, name);
    emit(out_text(flags), expr);
    emit(";\n");
}

static void emit_combiners(const PsKey *k)
{
    uint32_t n = k->control & 0xFF, flags = k->control >> 8, s;

    if (n > 8)
        n = 8;
    for (s = 0; s < n; s++) {
        uint32_t icw = k->color_icw[s], ocw = k->color_ocw[s];
        uint32_t aicw = k->alpha_icw[s], aocw = k->alpha_ocw[s];
        uint32_t fl = ocw >> 12, afl = aocw >> 12;

        emit("{R[1]=c0[%u];R[2]=c1[%u];\n", flags & 0x010 ? s : 0, flags & 0x100 ? s : 0);
        emit("bool m=%s;\n", flags & 1 ? "R[12].a>=0.5" : "(((int)(R[12].a*255))&1)!=0");
        emit("float3 A=%s,B=%s,C=%s,D=%s;\n", in_text(icw >> 24, 0), in_text(icw >> 16, 0),
             in_text(icw >> 8, 0), in_text(icw, 0));
        emit("float a=%s*%s,c=%s*%s;\n", in_text(aicw >> 24, 1), in_text(aicw >> 16, 1),
             in_text(aicw >> 8, 1), in_text(aicw, 1));
        emit("float3 pab=%s,pcd=%s;\n", fl & 2 ? "dot(A,B).xxx" : "A*B", fl & 1 ? "dot(C,D).xxx" : "C*D");
        emit_out("float3", "ab", fl, "pab");
        emit_out("float3", "cd", fl, "pcd");
        emit_out("float3", "ms", fl, fl & 4 ? "m?pcd:pab" : "pab+pcd");
        emit_out("float", "aab", afl, "a");
        emit_out("float", "acd", afl, "c");
        emit_out("float", "ams", afl, afl & 4 ? "m?c:a" : "a+c");
        if ((ocw >> 4) & 15)
            emit("R[%u].%s=ab%s;\n", (ocw >> 4) & 15, fl & 0x80 ? "rgba" : "rgb", fl & 0x80 ? ".rgbb" : "");
        if (ocw & 15)
            emit("R[%u].%s=cd%s;\n", ocw & 15, fl & 0x40 ? "rgba" : "rgb", fl & 0x40 ? ".rgbb" : "");
        if ((ocw >> 8) & 15)
            emit("R[%u].rgb=ms;\n", (ocw >> 8) & 15);
        if ((aocw >> 4) & 15)
            emit("R[%u].a=aab;\n", (aocw >> 4) & 15);
        if (aocw & 15)
            emit("R[%u].a=acd;\n", aocw & 15);
        if ((aocw >> 8) & 15)
            emit("R[%u].a=ams;\n", (aocw >> 8) & 15);
        emit("R[0]=0;}\n");
    }
    if (k->final0 || k->final1) {
        uint32_t f0 = k->final0, f1 = k->final1;
        emit("R[1]=fc0;R[2]=fc1;\n");
        emit("R[14]=float4(%s(%sR[5].rgb+%sR[12].rgb),0);\n", f1 & 0x80 ? "saturate" : "",
             f1 & 0x40 ? "1-" : "", f1 & 0x20 ? "1-" : "");
        emit("R[15]=float4(%s*%s,0);\n", in_text(f1 >> 24, 0), in_text(f1 >> 16, 0));
        emit("{float3 A=%s,B=%s,C=%s,D=%s;\n", in_text(f0 >> 24, 0), in_text(f0 >> 16, 0),
             in_text(f0 >> 8, 0), in_text(f0, 0));
        emit("o=float4(D+C*(1-A)+B*A,%s);}\n", in_text(f1 >> 8, 1));
    } else {
        emit("o=R[12];\n");
    }
}

/* t<st> = the texture at the HLSL coordinates `uv`, in the title's units. */
static void emit_sample(const PsKey *k, int st, const char *uv)
{
    uint32_t wrap = (k->stage_wrap >> (st * 2)) & 3;

    emit("{float2 c=(%s);", uv);
    if (wrap & 1) emit("c.x=frac(c.x);");
    if (wrap & 2) emit("c.y=frac(c.y);");
    emit("c*=scale[%d].xy;", st);
    if (k->stage_surface & (1u << st))
        emit("c=clamp(c,limit[%d].xy,limit[%d].zw);", st, st);
    if (k->stage_shadow & (1u << st))
        emit("t%d=T%d.SampleCmpLevelZero(S%d,c,saturate(i.t%d.z/q*scale[%d].z));\n", st, st, st, st, st);
    else
        emit("t%d=T%d.Sample(S%d,c);\n", st, st, st);
    if (k->stage_border & (1u << st))
        emit("float2 e=(%s)*scale[%d].xy;if(any(e<0)||any(e>limit[%d].zw+limit[%d].xy))t%d=scale[%d].w;",
             uv, st, st, st, st, st);
    emit("}\n");
    if (k->stage_opaque & (1u << st))
        emit("t%d.a=1;\n", st);
}

static void emit_stage(const PsKey *k, int st, uint32_t mode)
{
    static uint32_t seen;
    char uv[96];
    int j;

    if ((mode == 1 || mode == 2 || mode == 6) && !(k->stage_tex & (1u << st))) {
        emit("t%d=1;\n", st);
        return;
    }

    switch (mode) {
    case 0:
        return;
    case 1: case 2:
        emit("{float q=i.t%d.w!=0?i.t%d.w:1;", st, st);
        snprintf(uv, sizeof uv, "i.t%d.xy/q", st);
        emit_sample(k, st, uv);
        emit("}\n");
        return;
    case 6:                                       /* BUMPENVMAP (xemu psh.c) */
        j = st == 0 ? 0 : (int)(k->stage_input >> (st * 4)) & 3;
        emit("{float q=1;float2 d=t%d.bg;d=float2(dot(d,bump[%d].xw),dot(d,bump[%d].yz));\n", j, st, st);
        snprintf(uv, sizeof uv, "i.t%d.xy+d", st);
        emit_sample(k, st, uv);
        emit("}\n");
        return;
    case 4:
        emit("t%d=saturate(i.t%d);\n", st, st);
        return;
    case 5:
        emit("t%d=0;\n", st);
        for (j = 0; j < 4; j++)
            emit("if(i.t%d.%c%s0)discard;\n", st, "xyzw"[j],
                 (k->clip_planes >> (st * 4 + j)) & 1 ? ">=" : "<");
        return;
    default:
        /* shortcut: cube, luminance bump and dot-product stages read zero;
         * add them when this message shows up. */
        complain_once(&seen, mode, "texture stage mode", mode);
        emit("t%d=0;\n", st);
    }
}

static ID3D11PixelShader *compile_ps(const PsKey *k)
{
    static const char *const cmp[8] = { "true", "av>=ar", "av!=ar", "av>ar", "av<=ar", "av==ar", "av<ar", "false" };
    static unsigned count;
    static double ms_total;
    LARGE_INTEGER f, a, b;
    ID3DBlob *code = NULL, *err = NULL;
    ID3D11PixelShader *ps = NULL;
    int st;

    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    s_len = 0;
    emit("cbuffer C:register(b0){float4 c0[8],c1[8],fc0,fc1,fogc,scale[4],limit[4],bump[4],aref;};\n"
         "struct I{float4 p:SV_Position;float4 d0:D0;float4 d1:D1;float4 fog:FOG;"
         "float4 t0:T0;float4 t1:T1;float4 t2:T2;float4 t3:T3;};\n");
    for (st = 0; st < 4; st++)
        emit("Texture2D T%d:register(t%d);%s S%d:register(s%d);\n", st, st,
             k->stage_shadow & (1u << st) ? "SamplerComparisonState" : "SamplerState", st, st);
    emit("float4 main(I i):SV_Target{float4 o,t0=float4(0,0,0,1),t1=t0,t2=t0,t3=t0;\n");
    if (k->rc) {
        for (st = 0; st < 4; st++)
            emit_stage(k, st, (k->stage_program >> (st * 5)) & 31);
        emit("float4 R[16];R[0]=0;R[1]=0;R[2]=0;R[3]=float4(fogc.rgb,i.fog.x);R[4]=i.d0;R[5]=i.d1;"
             "R[6]=0;R[7]=0;R[8]=t0;R[9]=t1;R[10]=t2;R[11]=t3;R[12]=float4(0,0,0,%s);"
             "R[13]=0;R[14]=0;R[15]=0;\n", k->stage_program & 31 ? "t0.a" : "1");
        emit_combiners(k);
    } else {
        emit_stage(k, 0, k->stage_tex & 1);
        emit("o=saturate(i.d0)%s;\n", k->stage_tex & 1 ? "*t0" : "");
    }
    emit("o=saturate(o);\n");
    if (k->alpha_func)
        emit("int av=(int)(o.a*255+0.5),ar=(int)aref.x;if(%s)discard;\n", cmp[k->alpha_func & 7]);
    emit("return o;}\n");

    if (FAILED(D3DCompile(s_src, s_len, "combiner", NULL, NULL, "main", "ps_4_0",
                          D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &code, &err)))
        fprintf(stderr, "[D3D11] shader failed: %s\n%s\n",
                err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?", s_src);
    else
        ID3D11Device_CreatePixelShader(s_dev, ID3D10Blob_GetBufferPointer(code),
                                       ID3D10Blob_GetBufferSize(code), NULL, &ps);
    RELEASE(code); RELEASE(err);
    QueryPerformanceCounter(&b);
    ms_total += (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart;
    fprintf(stderr, "[D3D11] pixel shader %u, %.0f ms compiling so far\n", ++count, ms_total);
    return ps;
}

static ID3D11PixelShader *get_ps(const PsKey *k)
{
    uint32_t i = (uint32_t)hash_bytes(1, (const uint8_t *)k, sizeof *k) & 2047, n;

    for (n = 0; n < 2048; n++, i = (i + 1) & 2047) {
        if (s_ps[i].key.stage_tex == 0xFFFFFFFFu)
            break;
        if (!memcmp(&s_ps[i].key, k, sizeof *k))
            return s_ps[i].ps;
    }
    if (n == 2048) {                    /* full: start over in this slot */
        RELEASE(s_ps[i].ps);
    }
    s_ps[i].key = *k;
    s_ps[i].ps = compile_ps(k);
    return s_ps[i].ps;
}

/* ---- Fixed state -------------------------------------------------------- */

/* State objects by description. A title uses a few dozen. */
typedef struct { uint64_t hash; IUnknown *obj; } StateEntry;
enum { ST_BLEND, ST_DEPTH, ST_RASTER, ST_SAMPLER, ST_KINDS };
static StateEntry s_state[ST_KINDS][512];

static void *get_state(int kind, const void *desc, size_t size)
{
    uint64_t h = hash_bytes(1, (const uint8_t *)desc, size) | 1;
    StateEntry *e = &s_state[kind][(h >> 1) & 511];

    if (e->hash == h)
        return e->obj;
    RELEASE(e->obj);
    e->hash = h;
    switch (kind) {
    case ST_BLEND:
        ID3D11Device_CreateBlendState(s_dev, (const D3D11_BLEND_DESC *)desc, (ID3D11BlendState **)&e->obj);
        break;
    case ST_DEPTH:
        ID3D11Device_CreateDepthStencilState(s_dev, (const D3D11_DEPTH_STENCIL_DESC *)desc,
                                             (ID3D11DepthStencilState **)&e->obj);
        break;
    case ST_RASTER:
        ID3D11Device_CreateRasterizerState(s_dev, (const D3D11_RASTERIZER_DESC *)desc,
                                           (ID3D11RasterizerState **)&e->obj);
        break;
    default:
        ID3D11Device_CreateSamplerState(s_dev, (const D3D11_SAMPLER_DESC *)desc, (ID3D11SamplerState **)&e->obj);
    }
    return e->obj;
}

static D3D11_BLEND blend_factor(uint32_t f, int alpha)
{
    switch (f) {
    case 0x0000: return D3D11_BLEND_ZERO;
    case 0x0300: return alpha ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;
    case 0x0301: return alpha ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;
    case 0x0302: return D3D11_BLEND_SRC_ALPHA;
    case 0x0303: return D3D11_BLEND_INV_SRC_ALPHA;
    case 0x0304: return D3D11_BLEND_DEST_ALPHA;
    case 0x0305: return D3D11_BLEND_INV_DEST_ALPHA;
    case 0x0306: return alpha ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;
    case 0x0307: return alpha ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;
    case 0x0308: return D3D11_BLEND_SRC_ALPHA_SAT;
    case 0x8001: case 0x8003: return D3D11_BLEND_BLEND_FACTOR;
    case 0x8002: case 0x8004: return D3D11_BLEND_INV_BLEND_FACTOR;
    default:     return D3D11_BLEND_ONE;
    }
}

static void set_blend(const Nv2aRenderState *r)
{
    D3D11_BLEND_DESC d;
    D3D11_RENDER_TARGET_BLEND_DESC *t = &d.RenderTarget[0];
    uint32_t c = r->blend_color;
    float k[4] = { ((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f, (c >> 24) / 255.0f };

    memset(&d, 0, sizeof d);
    t->BlendEnable = r->blend_enable != 0;
    t->SrcBlend = blend_factor(r->blend_src, 0);
    t->DestBlend = blend_factor(r->blend_dst, 0);
    t->SrcBlendAlpha = blend_factor(r->blend_src, 1);
    t->DestBlendAlpha = blend_factor(r->blend_dst, 1);
    t->BlendOp = r->blend_eq == 0x800A ? D3D11_BLEND_OP_SUBTRACT
               : r->blend_eq == 0x800B ? D3D11_BLEND_OP_REV_SUBTRACT
               : r->blend_eq == 0x8007 ? D3D11_BLEND_OP_MIN
               : r->blend_eq == 0x8008 ? D3D11_BLEND_OP_MAX : D3D11_BLEND_OP_ADD;
    t->BlendOpAlpha = t->BlendOp;
    t->RenderTargetWriteMask = (UINT8)((r->color_mask & 0x00010000 ? D3D11_COLOR_WRITE_ENABLE_RED : 0)
                                     | (r->color_mask & 0x00000100 ? D3D11_COLOR_WRITE_ENABLE_GREEN : 0)
                                     | (r->color_mask & 0x00000001 ? D3D11_COLOR_WRITE_ENABLE_BLUE : 0)
                                     | (r->color_mask & 0x01000000 ? D3D11_COLOR_WRITE_ENABLE_ALPHA : 0));
    /* CONSTANT_ALPHA: D3D11 has one factor per channel, so spread the alpha. */
    if (r->blend_src == 0x8003 || r->blend_src == 0x8004 || r->blend_dst == 0x8003 || r->blend_dst == 0x8004)
        k[0] = k[1] = k[2] = k[3];
    ID3D11DeviceContext_OMSetBlendState(s_ctx, (ID3D11BlendState *)get_state(ST_BLEND, &d, sizeof d), k, 0xFFFFFFFFu);
}

static D3D11_STENCIL_OP stencil_op(uint32_t op)
{
    switch (op) {
    case 0x0000: return D3D11_STENCIL_OP_ZERO;
    case 0x1E01: return D3D11_STENCIL_OP_REPLACE;
    case 0x1E02: return D3D11_STENCIL_OP_INCR_SAT;
    case 0x1E03: return D3D11_STENCIL_OP_DECR_SAT;
    case 0x150A: return D3D11_STENCIL_OP_INVERT;
    case 0x8507: return D3D11_STENCIL_OP_INCR;
    case 0x8508: return D3D11_STENCIL_OP_DECR;
    default:     return D3D11_STENCIL_OP_KEEP;
    }
}

/* GL_NEVER 0x200 .. GL_ALWAYS 0x207 to D3D11's 1..8, the same order. */
static D3D11_COMPARISON_FUNC compare(uint32_t f)
{
    return (D3D11_COMPARISON_FUNC)(f >= 0x200 && f <= 0x207 ? f - 0x200 + 1 : D3D11_COMPARISON_ALWAYS);
}

static void set_depth(const Nv2aRenderState *r)
{
    D3D11_DEPTH_STENCIL_DESC d;

    memset(&d, 0, sizeof d);
    d.DepthEnable = r->depth_test_enable != 0;
    d.DepthWriteMask = r->depth_write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    d.DepthFunc = compare(r->depth_func);
    d.StencilEnable = r->stencil_enable != 0;
    d.StencilReadMask = (UINT8)r->stencil_func_mask;
    d.StencilWriteMask = (UINT8)r->stencil_write_mask;
    d.FrontFace.StencilFailOp = stencil_op(r->stencil_fail);
    d.FrontFace.StencilDepthFailOp = stencil_op(r->stencil_zfail);
    d.FrontFace.StencilPassOp = stencil_op(r->stencil_zpass);
    d.FrontFace.StencilFunc = compare(r->stencil_func);
    d.BackFace = d.FrontFace;
    ID3D11DeviceContext_OMSetDepthStencilState(s_ctx,
        (ID3D11DepthStencilState *)get_state(ST_DEPTH, &d, sizeof d), r->stencil_ref & 255);
}

static void set_raster(const Nv2aRenderState *r)
{
    D3D11_RASTERIZER_DESC d;

    memset(&d, 0, sizeof d);
    d.FillMode = D3D11_FILL_SOLID;
    d.CullMode = !r->cull_enable ? D3D11_CULL_NONE
               : r->cull_face == 0x404 ? D3D11_CULL_FRONT : D3D11_CULL_BACK;
    d.FrontCounterClockwise = r->front_face == 0x901;
    d.ScissorEnable = TRUE;
    d.DepthClipEnable = TRUE;
    if (r->poly_offset_enable) {
        d.DepthBias = (INT)lrintf(r->poly_offset_bias * (r->zeta_z16 ? 256.0f : 1.0f));
        d.SlopeScaledDepthBias = r->poly_offset_scale;
    }
    ID3D11DeviceContext_RSSetState(s_ctx, (ID3D11RasterizerState *)get_state(ST_RASTER, &d, sizeof d));
}

static D3D11_TEXTURE_ADDRESS_MODE address(uint32_t mode, int border_color)
{
    return mode == 1 ? D3D11_TEXTURE_ADDRESS_WRAP
         : mode == 2 ? D3D11_TEXTURE_ADDRESS_MIRROR
         : mode == 4 && border_color ? D3D11_TEXTURE_ADDRESS_BORDER : D3D11_TEXTURE_ADDRESS_CLAMP;
}

/* `shadow`: compare as SET_SHADOW_COMPARE_FUNC says, else -1. */
static ID3D11SamplerState *get_sampler(const Nv2aTexture *t, int shadow)
{
    static const uint8_t cmp[8] = { 1, 5, 3, 7, 2, 6, 4, 8 };   /* never > == >= < != <= always */
    D3D11_SAMPLER_DESC d;
    uint32_t min = (t->filter >> 16) & 0xFF, mag = (t->filter >> 24) & 0xF;
    int32_t bias = (int32_t)(t->filter << 19) >> 19;        /* 13 bits, 8 of them fraction */

    /* MIN: 1 point, 2 linear, both level 0; 3/5 point and 4/6 linear within a
     * level, with the nearest level (3, 4) or two levels blended (5, 6). */
    memset(&d, 0, sizeof d);
    d.Filter = D3D11_ENCODE_BASIC_FILTER(min == 2 || min == 4 || min >= 6, mag >= 2, min == 5 || min == 6, 0);
    d.AddressU = address(t->addr_u, t->border_color);
    d.AddressV = address(t->addr_v, t->border_color);
    d.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    d.MipLODBias = (float)bias / 256.0f;
    d.MaxAnisotropy = s_aniso;
    if (s_aniso > 1 && min >= 4 && mag >= 2)    /* only where the title filters */
        d.Filter = D3D11_FILTER_ANISOTROPIC;
    d.ComparisonFunc = D3D11_COMPARISON_NEVER;
    if (shadow >= 0) {
        d.Filter = mag == 1 ? D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT : D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        d.ComparisonFunc = (D3D11_COMPARISON_FUNC)cmp[shadow & 7];
    }
    d.BorderColor[0] = ((t->border >> 16) & 255) / 255.0f;
    d.BorderColor[1] = ((t->border >> 8) & 255) / 255.0f;
    d.BorderColor[2] = (t->border & 255) / 255.0f;
    d.BorderColor[3] = (t->border >> 24) / 255.0f;
    d.MaxLOD = min <= 2 ? 0.0f : D3D11_FLOAT32_MAX;
    return (ID3D11SamplerState *)get_state(ST_SAMPLER, &d, sizeof d);
}

/* ---- The back end ------------------------------------------------------- */

static void update_cb(ID3D11Buffer *cb, void *last, const void *now, size_t size)
{
    D3D11_MAPPED_SUBRESOURCE m;

    if (!memcmp(last, now, size)
        || FAILED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
        return;
    memcpy(m.pData, now, size);
    memcpy(last, now, size);
    ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)cb, 0);
}

static void d3d_clear(const Nv2aSurface *s, const Nv2aRenderState *rs, uint32_t flags, uint32_t argb, uint32_t zs)
{
    if (flags & 0xF0) {
        ColorSurf *c = get_color(s);
        if (c) {
            float k[4];
            nv2a_rc_unpack(argb, k);
            /* shortcut: clears the whole texture, not only the clip; every
             * clear VEXX sends covers its surface. */
            ID3D11DeviceContext_ClearRenderTargetView(s_ctx, c->rtv, k);
            note_shown(c, s);
        }
    }
    if (flags & 3) {
        DepthSurf *d = get_depth(rs->zeta_va);
        float z = rs->zeta_z16 ? (float)(zs & 0xFFFF) / 65535.0f : (float)(zs >> 8) / 16777215.0f;
        if (d)
            ID3D11DeviceContext_ClearDepthStencilView(s_ctx, d->dsv,
                (flags & 1 ? D3D11_CLEAR_DEPTH : 0) | (flags & 2 ? D3D11_CLEAR_STENCIL : 0), z, (UINT8)zs);
    }
}

/* A batch sent in screen space, in the form the vertex programs give. */
static void short_to_full(const Nv2aVertex *v, Nv2aVshOutput *o)
{
    memset(o, 0, sizeof *o);
    o->pos[0] = v->x; o->pos[1] = v->y; o->pos[2] = v->z;
    o->pos[3] = v->rhw > 0.0f ? 1.0f / v->rhw : 1.0f;
    nv2a_rc_unpack(v->diffuse, o->d0);
    o->fog[0] = 1.0f;
    o->tex[0][0] = v->u; o->tex[0][1] = v->v; o->tex[0][3] = 1.0f;
}

/* Widescreen: the title draws its flat things for 4:3. Display, text and menus
 * have a w of exactly 1; menu scenes are 640 away from a camera that
 * vexx_hooks.c has made wider already. Such an x becomes x * scale + shift.
 * What covers the whole width, such as the dark sheet behind the pause menu,
 * has to go on doing that, and what waits outside the picture stays outside.
 * The title draws the display first in a frame, then the sheet of a menu or the
 * bars of a dialogue: until one of those comes, things keep to their edge.
 * A hint during play has no bars: what comes after its plate and lies on it
 * is its text and stays with it.
 * Returns 1 for the plate of a dialogue. It comes out of the left edge and only
 * its right end is round; in the middle of a wide picture it needs two. */
static int flat_fit(const Nv2aSurface *s, const Nv2aBatch *b, float *scale, float *shift)
{
    extern float vexx_wide;
    extern int vexx_world;
    static LONG frame;
    static int in_menu;
    static float plate0, plate1;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, w0 = 1e9f, w1 = -1e9f;
    float width = (float)s->width, mid = width / 2, to0, to1, c;
    uint32_t i;

    *scale = 1.0f;
    *shift = 0.0f;
    if (vexx_wide == 1.0f || !vexx_world || !b->xverts || !b->count || s->width < 640)
        return 0;
    if (frame != vexx_d3d11_flips()) {
        frame = vexx_d3d11_flips();
        in_menu = 0;
        plate0 = plate1 = 0.0f;
    }
    for (i = 0; i < b->count; i++) {
        const float *p = b->xverts[i].pos;
        if (p[3] != 1.0f && (b->count != 6 || p[3] < 600.0f || p[3] > 680.0f))
            return 0;
        x0 = fminf(x0, p[0]);
        x1 = fmaxf(x1, p[0]);
        y0 = fminf(y0, p[1]);
        y1 = fmaxf(y1, p[1]);
        w0 = fminf(w0, p[3]);
        w1 = fmaxf(w1, p[3]);
    }
    if (w0 != 1.0f) {           /* did it cover the width before the camera got wider? */
        if (mid + (x0 - mid) * vexx_wide <= 0.0f && mid + (x1 - mid) * vexx_wide >= width) {
            *scale = vexx_wide;
            *shift = mid - mid * vexx_wide;
            in_menu = 1;
        }
        return 0;
    }
    if (x0 <= 2.0f && x1 >= width - 2.0f) {
        in_menu |= y0 > 1.0f || y1 < (float)s->height - 1.0f;    /* a bar, not a fade */
        return 0;
    }
    if (w1 != 1.0f || x1 <= 0.0f || x0 >= width)
        return 0;
    c = (x0 + x1) / 2 / width;
    if (!in_menu && (c < 0.36f || c > 0.64f) && (y0 < plate0 || y1 > plate1)) {
        *scale = 1.0f / vexx_wide;
        *shift = c > 0.5f ? width - width / vexx_wide : 0.0f;
        return 0;
    }
    if (x1 - x0 > mid && x0 < 0.0f && y0 > (float)s->height * 0.7f) {
        *scale = 1.0f / vexx_wide;
        *shift = mid - mid / vexx_wide;
        plate0 = plate1 > 0.0f ? fminf(plate0, y0) : y0;
        plate1 = fmaxf(plate1, y1);
        return 1;
    }
    to0 = mid + (x0 - mid) / vexx_wide;
    to1 = mid + (x1 - mid) / vexx_wide;
    if (x1 - x0 > mid && x0 <= 0.0f) {          /* a panel that grows out of the edge */
        to0 = x0;
    } else if (x1 - x0 > mid && x1 >= width) {
        to1 = x1;
    } else if ((c = fabsf((x0 + x1) / 2 - mid)) > mid * 0.9f) {
        /* Sliding in or out: 0.9 of the way is in place, 1.2 is where it was. */
        float away = fminf((c / mid - 0.9f) / 0.3f, 1.0f) * (c - c / vexx_wide);
        away = x0 + x1 > width ? away : -away;
        to0 += away;
        to1 += away;
    }
    if (x1 > x0) {
        *scale = (to1 - to0) / (x1 - x0);
        *shift = to0 - x0 * *scale;
    }
    return 0;
}

static void draw_batch(const Nv2aSurface *s, const Nv2aBatch *b)
{
    static PsConst last_ps;
    const Nv2aRenderState *r = b->state;
    ColorSurf *c = get_color(s);
    DepthSurf *d = r->depth_test_enable || r->stencil_enable ? get_depth(r->zeta_va) : NULL;
    ID3D11ShaderResourceView *srv[4] = { 0 };
    ID3D11SamplerState *smp[4] = { 0 };
    ID3D11PixelShader *ps;
    PsKey key;
    PsConst pc;
    float vc[4] = { 2.0f / SURF_W, -2.0f / SURF_H, 1.0f / (r->zeta_z16 ? 65535.0f : 16777215.0f), 0.0f };
    D3D11_RECT sc = { lrintf((float)r->scissor[0] * s_scale), lrintf((float)r->scissor[1] * s_scale),
                      lrintf((float)r->scissor[2] * s_scale), lrintf((float)r->scissor[3] * s_scale) };
    uint32_t program, i, n;
    float flat, shift;
    int st, twin;

    if (!c)
        return;
    memset(&key, 0, sizeof key);
    memset(&pc, 0, sizeof pc);
    if (b->rc) {
        uint32_t stages = b->rc->control & 0xFF;
        if (stages > 8)
            stages = 8;
        key.rc = 1;
        for (i = 0; i < stages; i++) {
            key.color_icw[i] = b->rc->color_icw[i];
            key.alpha_icw[i] = b->rc->alpha_icw[i];
            key.color_ocw[i] = b->rc->color_ocw[i];
            key.alpha_ocw[i] = b->rc->alpha_ocw[i];
        }
        for (i = 0; i < 8; i++) {
            nv2a_rc_unpack(b->rc->factor0[i], pc.c0[i]);
            nv2a_rc_unpack(b->rc->factor1[i], pc.c1[i]);
        }
        nv2a_rc_unpack(b->rc->final_c0, pc.fc0);
        nv2a_rc_unpack(b->rc->final_c1, pc.fc1);
        key.final0 = b->rc->final0;
        key.final1 = b->rc->final1;
        key.control = b->rc->control;
        key.stage_program = b->rc->stage_program;
        for (st = 0; st < 4; st++)
            if (((key.stage_program >> (st * 5)) & 31) == 5)
                key.clip_planes |= b->clip_plane_mode & (15u << (st * 4));
    }
    program = key.rc ? key.stage_program : (b->texture != NULL);
    /* FOG_COLOR is R in bits 0-7, the reverse of a D3DCOLOR. */
    nv2a_rc_unpack(b->fog_color, pc.fog);
    { float t = pc.fog[0]; pc.fog[0] = pc.fog[2]; pc.fog[2] = t; }
    if (r->alpha_test_enable && r->alpha_func != 0x207) {
        key.alpha_func = (r->alpha_func & 7) | 8;
        pc.alpha_ref[0] = (float)(r->alpha_ref & 255);
    }

    for (st = 0; st < 4; st++) {
        const Nv2aTexture *t = &b->stages[st];
        uint32_t mode = (program >> (st * 5)) & 31;
        int normalised = b->xverts && t->normalised, shadow = -1;
        float tw = normalised ? (float)t->width : 1.0f, th = normalised ? (float)t->height : 1.0f;
        ColorSurf *from;

        if ((mode != 1 && mode != 2 && mode != 6) || !(b->stage_valid & (1u << st)))
            continue;
        if (mode == 6) {
            if (st >= 2)                /* stage 1 always reads stage 0 */
                key.stage_input |= ((b->stage_input >> (8 + st * 4)) & 3) << (st * 4);
            memcpy(pc.bump[st], b->bump_mat[st], sizeof pc.bump[st]);
        }
        from = surface_texture(t);
        if (from || depth_format(t->color)) {
            key.stage_surface |= 1u << st;
            pc.scale[st][0] = tw / SURF_W;
            pc.scale[st][1] = th / SURF_H;
            pc.limit[st][0] = 0.5f / s_scale / SURF_W;
            pc.limit[st][1] = 0.5f / s_scale / SURF_H;
            pc.limit[st][2] = ((float)t->width - 0.5f / s_scale) / SURF_W;
            pc.limit[st][3] = ((float)t->height - 0.5f / s_scale) / SURF_H;
            if (normalised)
                key.stage_wrap |= ((t->addr_u == 1) | (t->addr_v == 1) << 1) << (st * 2);
        }
        if (depth_format(t->color)) {
            DepthSurf *z = depth_texture(t);
            srv[st] = z ? z->srv : NULL;
            pc.scale[st][2] = 1.0f / (t->color == 0x2C || t->color == 0x30 ? 65535.0f : 16777215.0f);
            shadow = (int)b->shadow_func;
            /* shortcut: any border counts as the far plane, which is what a
             * shadow map uses (VEXX sends 0xFFFFFFFF), and colour surfaces
             * ignore theirs. */
            if (t->border_color && (t->addr_u == 4 || t->addr_v == 4)) {
                key.stage_border |= 1u << st;
                pc.scale[st][3] = shadow >= 4 ? 1.0f : 0.0f;    /* < != <= always */
            }
            if (z)
                key.stage_shadow |= 1u << st;
        } else if (from) {                     /* a surface drawn earlier */
            if (from == c) {            /* ...or this one: sample a copy */
                D3D11_BOX box = { 0, 0, 0, (UINT)ceilf((float)(t->width < SURF_W ? t->width : SURF_W) * s_scale),
                                  (UINT)ceilf((float)(t->height < SURF_H ? t->height : SURF_H) * s_scale), 1 };
                ID3D11DeviceContext_CopySubresourceRegion(s_ctx, (ID3D11Resource *)s_scratch, 0, 0, 0, 0,
                                                          (ID3D11Resource *)c->tex, 0, &box);
                srv[st] = s_scratch_srv;
            } else {
                srv[st] = from->srv;
            }
            if (t->color == 0x1E || t->color == 0x07 || from->bpp == 2)
                key.stage_opaque |= 1u << st;
        } else {
            srv[st] = get_texture(t);
            pc.scale[st][0] = normalised ? 1.0f : 1.0f / (float)t->width;
            pc.scale[st][1] = normalised ? 1.0f : 1.0f / (float)t->height;
        }
        if (srv[st]) {
            key.stage_tex |= 1u << st;
            smp[st] = get_sampler(t, shadow);
        }
    }
    ps = get_ps(&key);
    if (!ps)
        return;

    /* Unbind first: a surface cannot be target and texture at once. */
    {
        ID3D11ShaderResourceView *none[4] = { 0 };
        ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 4, none);
    }
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 1, &c->rtv, d ? d->dsv : NULL);
    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 4, srv);
    ID3D11DeviceContext_PSSetSamplers(s_ctx, 0, 4, smp);
    ID3D11DeviceContext_PSSetShader(s_ctx, ps, NULL, 0);
    ID3D11DeviceContext_RSSetScissorRects(s_ctx, 1, &sc);
    set_blend(r);
    set_depth(r);
    set_raster(r);
    update_cb(s_ps_cb, &last_ps, &pc, sizeof pc);
    update_cb(s_vs_cb, s_vs_last, vc, sizeof vc);
    twin = flat_fit(s, b, &flat, &shift);
    if (twin) {                         /* the right half, then the same mirrored */
        sc.left = lrintf((float)s->width * 0.5f * s_scale);
        ID3D11DeviceContext_RSSetScissorRects(s_ctx, 1, &sc);
    }

again:
    for (i = 0; i < b->count; i += n) {
        Nv2aVshOutput *out;

        n = b->count - i < VB_VERTS ? b->count - i : VB_VERTS;
        out = map_verts(n);
        if (!out)
            return;
        if (b->xverts) {
            uint32_t k;
            memcpy(out, b->xverts + i, n * sizeof *out);
            for (k = 0; k < n && flat != 1.0f; k++) {
                if (flat < 0.0f)        /* a mirrored triangle would turn its back */
                    out[k] = b->xverts[i + k - k % 3 + (3 - k % 3) % 3];
                out[k].pos[0] = out[k].pos[0] * flat + shift;
            }
        } else {
            uint32_t k;
            for (k = 0; k < n; k++)
                short_to_full(&b->vertices[i + k], &out[k]);
        }
        ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_vb, 0);
        ID3D11DeviceContext_Draw(s_ctx, n, s_vb_used);
        s_vb_used += n;
    }
    if (twin) {
        twin = 0;
        sc.right = sc.left;
        sc.left = lrintf((float)r->scissor[0] * s_scale);
        ID3D11DeviceContext_RSSetScissorRects(s_ctx, 1, &sc);
        flat = -flat;
        shift = (float)s->width - shift;
        goto again;
    }
    note_shown(c, s);
}

static void d3d_draw(const Nv2aSurface *s, const Nv2aBatch *b)
{
    int64_t t = ticks();
    draw_batch(s, b);
    s_stat.draw += ticks() - t;
    s_stat.draws++;
    s_stat.verts += b->count;
}

static void read_back(void)
{
    const Nv2aSurface *s = &s_shown.s;
    uint32_t w, h, y;
    D3D11_MAPPED_SUBRESOURCE m;

    if (!s_shown.c || s_shown.c->bpp != 4)
        return;
    w = s->clip_x + s->width;
    h = s->clip_y + s->height;
    if (w > SURF_W) w = SURF_W;
    if (h > SURF_H) h = SURF_H;
    if (w * 4 > s->pitch) w = s->pitch / 4;
    {
        D3D11_BOX b = { 0, 0, 0, w, h, 1 };
        blit(s_shown.c->srv, (float)w, (float)h, s_native_rtv, 0, 0, (float)w, (float)h);
        ID3D11DeviceContext_CopySubresourceRegion(s_ctx, (ID3D11Resource *)s_staging, 0, 0, 0, 0,
                                                  (ID3D11Resource *)s_native, 0, &b);
    }
    if (FAILED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)s_staging, 0, D3D11_MAP_READ, 0, &m))) {
        static int told;
        if (!told++)
            fprintf(stderr, "[D3D11] readback failed: 0x%08lX\n",
                    (unsigned long)ID3D11Device_GetDeviceRemovedReason(s_dev));
        return;
    }
    for (y = 0; y < h; y++)
        memcpy((uint8_t *)guest(s->color_va) + (size_t)y * s->pitch,
               (const uint8_t *)m.pData + (size_t)y * m.RowPitch, w * 4);
    ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_staging, 0);
    s_shown.c->mem = hash_bytes(1, guest(s_shown.c->va), SURF_HASHED);
}

/* ---- The window --------------------------------------------------------- */

static struct { HWND hwnd; IDXGISwapChain1 *chain; ID3D11RenderTargetView *rtv; UINT w, h; int failed; } s_win;

static void open_chain(void)
{
    DXGI_SWAP_CHAIN_DESC1 d = { .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .SampleDesc = { 1, 0 },
                                .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, .BufferCount = 3,
                                .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD };
    IDXGIFactory2 *f = NULL;
    HRESULT hr;

    s_win.hwnd = (HWND)xbox_FramebufferWindowTake();
    if (!s_win.hwnd)
        return;                             /* not open yet */
    hr = CreateDXGIFactory2(0, &IID_IDXGIFactory2, (void **)&f);
    if (SUCCEEDED(hr))
        hr = IDXGIFactory2_CreateSwapChainForHwnd(f, (IUnknown *)s_dev, s_win.hwnd, &d, NULL, NULL, &s_win.chain);
    if (SUCCEEDED(hr))                      /* Alt+Enter belongs to the window */
        IDXGIFactory2_MakeWindowAssociation(f, s_win.hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    RELEASE(f);
    s_win.failed = FAILED(hr);
    fprintf(stderr, "[D3D11] swap chain: 0x%08lX\n", (unsigned long)hr);
}

/* Pictures over the game's: the menu and short messages. Set by the title's
 * thread, drawn by the one that shows frames. */
static struct {
    SRWLOCK lock;
    uint32_t *px;               /* premultiplied BGRA, w x h window pixels */
    int x, y, w, h, dirty;
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
    ID3D11BlendState *blend;
} s_over[VEXX_OVERLAYS];
static float s_aspect = 4.0f / 3.0f;
static volatile LONG64 s_aspect_at;             /* when it was last set */
static volatile LONG s_flips;

void vexx_d3d11_overlay(int i, const uint32_t *px, int x, int y, int w, int h)
{
    AcquireSRWLockExclusive(&s_over[i].lock);
    free(s_over[i].px);
    s_over[i].px = px ? malloc((size_t)w * h * 4) : NULL;
    if (s_over[i].px)
        memcpy(s_over[i].px, px, (size_t)w * h * 4);
    s_over[i].x = x;
    s_over[i].y = y;
    s_over[i].w = w;
    s_over[i].h = h;
    s_over[i].dirty = 1;
    ReleaseSRWLockExclusive(&s_over[i].lock);
}

static void draw_overlay(int i)
{
    AcquireSRWLockExclusive(&s_over[i].lock);
    if (s_over[i].dirty) {
        RELEASE(s_over[i].srv);
        RELEASE(s_over[i].tex);
        if (s_over[i].px) {
            D3D11_TEXTURE2D_DESC d = { (UINT)s_over[i].w, (UINT)s_over[i].h, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 },
                                       D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
            D3D11_SUBRESOURCE_DATA init = { s_over[i].px, (UINT)s_over[i].w * 4, 0 };
            if (SUCCEEDED(ID3D11Device_CreateTexture2D(s_dev, &d, &init, &s_over[i].tex)))
                ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_over[i].tex, NULL, &s_over[i].srv);
        }
        s_over[i].dirty = 0;
    }
    if (s_over[i].srv && !s_over[i].blend) {
        D3D11_BLEND_DESC b = { 0 };
        D3D11_RENDER_TARGET_BLEND_DESC t = { TRUE, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD,
                                             D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, 15 };
        b.RenderTarget[0] = t;
        ID3D11Device_CreateBlendState(s_dev, &b, &s_over[i].blend);
    }
    if (s_over[i].srv && s_over[i].blend) {
        s_blit_blend = s_over[i].blend;
        blit(s_over[i].srv, SURF_W, SURF_H, s_win.rtv, (float)s_over[i].x, (float)s_over[i].y,
             (float)s_over[i].w, (float)s_over[i].h);
        s_blit_blend = NULL;
    }
    ReleaseSRWLockExclusive(&s_over[i].lock);
}

/* A surface as a 4:3 picture (16:9 with the widescreen option) in the middle
 * of the window. No vsync: the title keeps its own 60 Hz, and waiting here
 * would hold up its GPU. */
static void show(ColorSurf *c, const Nv2aSurface *s)
{
    static const float black[4] = { 0, 0, 0, 1 };
    ID3D11Texture2D *back = NULL;
    /* Films and loading screens are 4:3, and nobody sets it during those. */
    float aspect = (LONG64)GetTickCount64() - s_aspect_at < 250 ? s_aspect : 4.0f / 3.0f;
    float w, h;
    RECT r;
    int i;

    if (!GetClientRect(s_win.hwnd, &r) || r.right <= 0 || r.bottom <= 0)
        return;                             /* minimised */
    if (!s_win.rtv || (UINT)r.right != s_win.w || (UINT)r.bottom != s_win.h) {
        ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 0, NULL, NULL);
        RELEASE(s_win.rtv);
        ID3D11DeviceContext_Flush(s_ctx);
        if (FAILED(IDXGISwapChain1_ResizeBuffers(s_win.chain, 0, (UINT)r.right, (UINT)r.bottom, DXGI_FORMAT_UNKNOWN, 0))
            || FAILED(IDXGISwapChain1_GetBuffer(s_win.chain, 0, &IID_ID3D11Texture2D, (void **)&back)))
            return;
        ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)back, NULL, &s_win.rtv);
        RELEASE(back);
        if (!s_win.rtv)
            return;
        s_win.w = (UINT)r.right;
        s_win.h = (UINT)r.bottom;
    }
    ID3D11DeviceContext_ClearRenderTargetView(s_ctx, s_win.rtv, black);
    h = (float)s_win.h < (float)s_win.w / aspect ? (float)s_win.h : (float)s_win.w / aspect;
    w = h * aspect;
    /* The whole row, so both halves of a 2x1 anti-aliased pixel get mixed. */
    if (c) {
        float sw = (float)(s->pitch / s->bytes_per_pixel), sh = 480.0f * (float)s->aa_sy;
        ID3D11ShaderResourceView *from = c->srv;
        /* At the size it was drawn, before it is scaled: a film or a loading
         * screen gets sharpened, since it comes at the console's size; the
         * world gets its edges smoothed. */
        extern int vexx_world;
        ID3D11PixelShader *pass = vexx_world ? (s_fxaa ? s_fxaa_ps : NULL) : s_scale > 1.0f ? s_sharp_ps : NULL;
        if (pass && s_aa_rtv) {
            s_blit_with = pass;
            blit(c->srv, sw, sh, s_aa_rtv, 0, 0, sw * s_scale, sh * s_scale);
            s_blit_with = NULL;
            from = s_aa_srv;
        }
        blit(from, sw, sh, s_win.rtv, floorf(((float)s_win.w - w) * 0.5f), floorf(((float)s_win.h - h) * 0.5f), w, h);
    }
    for (i = 0; i < VEXX_OVERLAYS; i++)
        draw_overlay(i);
    IDXGISwapChain1_Present(s_win.chain, (UINT)s_vsync, 0);
}

static void d3d_present_sync(void)
{
    static int dump = -1;
    int64_t t = ticks();

    if (dump < 0)
        dump = getenv("RECOMP_FB_DUMP") != NULL;
    if (!s_win.chain && !s_win.failed)
        open_chain();
    if (dump || !s_win.chain)
        read_back();
    if (s_win.chain && s_shown.c)
        show(s_shown.c, &s_shown.s);
    if (s_shown.c) {
        s_last.c = s_shown.c;
        s_last.s = s_shown.s;
    }
    s_shown.c = NULL;
    InterlockedIncrement(&s_flips);
    s_stat.sync += ticks() - t;
}

static void d3d_flip(void)
{
    if (s_stat.on)
        print_stats();
    if ((++s_frame & 255) == 0)
        drop_old_textures();
}

static const char k_vs[] =
    "cbuffer C:register(b0){float4 k;};\n"
    "struct O{float4 p:SV_Position;float4 d0:D0;float4 d1:D1;float4 fog:FOG;"
    "float4 t0:T0;float4 t1:T1;float4 t2:T2;float4 t3:T3;};\n"
    "O main(float4 p:P,float4 d0:D0,float4 d1:D1,float4 fog:FOG,"
    "float4 t0:T0,float4 t1:T1,float4 t2:T2,float4 t3:T3){O o;\n"
    "o.p=float4((p.x*k.x-1)*p.w,(p.y*k.y+1)*p.w,p.z*k.z*p.w,p.w);\n"
    "o.d0=d0;o.d1=d1;o.fog=fog;o.t0=t0;o.t1=t1;o.t2=t2;o.t3=t3;return o;}\n";

static const char k_blit[] =
    "Texture2D T:register(t0);SamplerState S:register(s0);\n"
    "float4 main(float4 p:SV_Position,float4 d0:D0,float4 d1:D1,float4 fog:FOG,float4 t0:T0):SV_Target"
    "{return T.Sample(S,t0.xy);}\n";

/* FXAA after Timothy Lottes' 3.11: where the brightness jumps, find the ends
 * of the edge along it and blend across by how far this pixel is from them.
 * shortcut: the search may read past the part of the surface the frame uses,
 * which can tint the outermost pixel row; nobody has seen it in this title. */
static const char k_fxaa[] =
    "Texture2D T:register(t0);SamplerState S:register(s0);\n"
    "float L(float2 u){return dot(T.SampleLevel(S,u,0).rgb,float3(0.299,0.587,0.114));}\n"
    "float4 main(float4 p:SV_Position,float4 d0:D0,float4 d1:D1,float4 fog:FOG,float4 t0:T0):SV_Target{\n"
    "float W,H;T.GetDimensions(W,H);float2 r=float2(1/W,1/H),u=t0.xy;float4 c=T.SampleLevel(S,u,0);\n"
    "float m=dot(c.rgb,float3(0.299,0.587,0.114)),n=L(u+float2(0,-r.y)),s=L(u+float2(0,r.y)),e=L(u+float2(r.x,0)),w=L(u-float2(r.x,0));\n"
    "float hi=max(m,max(max(n,s),max(e,w))),lo=min(m,min(min(n,s),min(e,w))),range=hi-lo;\n"
    "if(range<max(0.0312,hi*0.125))return c;\n"
    "float nw=L(u-r),ne=L(u+float2(r.x,-r.y)),sw=L(u+float2(-r.x,r.y)),se=L(u+r);\n"
    "bool horz=abs(nw+sw-2*w)+2*abs(n+s-2*m)+abs(ne+se-2*e)>=abs(nw+ne-2*n)+2*abs(w+e-2*m)+abs(sw+se-2*s);\n"
    "float l1=horz?n:w,l2=horz?s:e,g1=abs(l1-m),g2=abs(l2-m),st=horz?r.y:r.x;bool first=g1>=g2;\n"
    "float g=max(g1,g2)*0.25,le=first?(l1+m)*0.5:(l2+m)*0.5;if(first)st=-st;\n"
    "float2 cu=u;if(horz)cu.y+=st*0.5;else cu.x+=st*0.5;float2 o=horz?float2(r.x,0):float2(0,r.y);\n"
    "float2 u1=cu-o,u2=cu+o;float e1=L(u1)-le,e2=L(u2)-le;bool h1=abs(e1)>=g,h2=abs(e2)>=g;\n"
    "float q[10]={1,1,1,1,1.5,2,2,2,4,8};\n"
    "[loop]for(int i=0;i<10&&!(h1&&h2);i++){if(!h1){u1-=o*q[i];e1=L(u1)-le;h1=abs(e1)>=g;}if(!h2){u2+=o*q[i];e2=L(u2)-le;h2=abs(e2)>=g;}}\n"
    "float a=horz?u.x-u1.x:u.y-u1.y,b=horz?u2.x-u.x:u2.y-u.y;bool near1=a<b;\n"
    "float f=(((near1?e1:e2)<0)!=((m-le)<0))?0.5-min(a,b)/(a+b):0;\n"
    "float avg=(2*(n+s+e+w)+nw+ne+sw+se)/12,k=saturate(abs(avg-m)/range);k=(-2*k+3)*k*k;f=max(f,k*k*0.75);\n"
    "if(horz)u.y+=f*st;else u.x+=f*st;return T.SampleLevel(S,u,0);}\n";

/* Contrast-adaptive sharpening after AMD's CAS, over one pixel of the
 * console: little where the picture is already sharp, more where it is soft. */
static const char k_sharp[] =
    "Texture2D T:register(t0);SamplerState S:register(s0);\n"
    "float4 main(float4 p:SV_Position,float4 d0:D0,float4 d1:D1,float4 fog:FOG,float4 t0:T0):SV_Target{\n"
    "float W,H;T.GetDimensions(W,H);float2 r=float2(t0.z/W,t0.z/H),u=t0.xy;\n"
    "float4 c=T.SampleLevel(S,u,0);float3 n=T.SampleLevel(S,u-float2(0,r.y),0).rgb,s=T.SampleLevel(S,u+float2(0,r.y),0).rgb;\n"
    "float3 e=T.SampleLevel(S,u+float2(r.x,0),0).rgb,w=T.SampleLevel(S,u-float2(r.x,0),0).rgb;\n"
    "float3 lo=min(c.rgb,min(min(n,s),min(e,w))),hi=max(c.rgb,max(max(n,s),max(e,w)));\n"
    "float3 a=sqrt(saturate(min(lo,1-hi)/max(hi,1e-4)))*(-1.0/6.5);\n"
    "return float4(saturate((c.rgb+(n+s+e+w)*a)/(1+4*a)),c.a);}\n";

static ID3D11Buffer *make_dynamic(UINT bytes, UINT bind)
{
    D3D11_BUFFER_DESC d = { bytes, D3D11_USAGE_DYNAMIC, bind, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    ID3D11Buffer *b = NULL;
    ID3D11Device_CreateBuffer(s_dev, &d, NULL, &b);
    return b;
}

static int make_scratch(void)
{
    RELEASE(s_scratch_srv);
    RELEASE(s_scratch);
    s_scratch = make_tex(s_scale, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0);
    if (s_scratch)
        ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_scratch, NULL, &s_scratch_srv);
    RELEASE(s_aa_srv);
    RELEASE(s_aa_rtv);
    RELEASE(s_aa);
    s_aa = make_tex(s_scale, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
                    D3D11_USAGE_DEFAULT, 0);
    if (s_aa) {                         /* without it the frame goes on without FXAA */
        ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_aa, NULL, &s_aa_srv);
        ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)s_aa, NULL, &s_aa_rtv);
    }
    return s_scratch_srv != NULL;
}

static float scale_of(int height)
{
    return (float)(height < 480 ? 480 : height > 2160 ? 2160 : height) / 480.0f;
}

static int make_device(void)
{
    static const char *const names[8] = { "P", "D", "D", "FOG", "T", "T", "T", "T" };
    static const UINT index[8] = { 0, 0, 1, 0, 0, 1, 2, 3 };
    D3D11_INPUT_ELEMENT_DESC el[8];
    D3D11_SAMPLER_DESC sd = { .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                              .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                              .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX };
    const char *e = getenv("VEXX_HEIGHT");
    int height = e ? atoi(e) : 480;
    ID3DBlob *code = NULL, *err = NULL;
    UINT stride = sizeof(Nv2aVshOutput), zero = 0;
    uint32_t i;

    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                 NULL, 0, D3D11_SDK_VERSION, &s_dev, NULL, &s_ctx)))
        return 0;
    if (FAILED(D3DCompile(k_vs, sizeof k_vs - 1, "vs", NULL, NULL, "main", "vs_4_0", 0, 0, &code, &err))) {
        fprintf(stderr, "[D3D11] vertex shader failed: %s\n",
                err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
        return 0;
    }
    for (i = 0; i < 8; i++) {
        D3D11_INPUT_ELEMENT_DESC e = { names[i], index[i], DXGI_FORMAT_R32G32B32A32_FLOAT, 0, i * 16,
                                       D3D11_INPUT_PER_VERTEX_DATA, 0 };
        el[i] = e;
    }
    ID3D11Device_CreateVertexShader(s_dev, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code),
                                    NULL, &s_vs);
    ID3D11Device_CreateInputLayout(s_dev, el, 8, ID3D10Blob_GetBufferPointer(code),
                                   ID3D10Blob_GetBufferSize(code), &s_layout);
    RELEASE(code); RELEASE(err);
    if (FAILED(D3DCompile(k_blit, sizeof k_blit - 1, "blit", NULL, NULL, "main", "ps_4_0", 0, 0, &code, &err)))
        return 0;
    ID3D11Device_CreatePixelShader(s_dev, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code),
                                   NULL, &s_blit_ps);
    RELEASE(code); RELEASE(err);
    if (SUCCEEDED(D3DCompile(k_fxaa, sizeof k_fxaa - 1, "fxaa", NULL, NULL, "main", "ps_4_0", 0, 0, &code, &err)))
        ID3D11Device_CreatePixelShader(s_dev, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code),
                                       NULL, &s_fxaa_ps);
    else
        fprintf(stderr, "[D3D11] FXAA shader failed: %s\n", err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
    RELEASE(code); RELEASE(err);
    if (SUCCEEDED(D3DCompile(k_sharp, sizeof k_sharp - 1, "sharp", NULL, NULL, "main", "ps_4_0", 0, 0, &code, &err)))
        ID3D11Device_CreatePixelShader(s_dev, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code),
                                       NULL, &s_sharp_ps);
    else
        fprintf(stderr, "[D3D11] sharpening shader failed: %s\n", err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
    RELEASE(code); RELEASE(err);
    ID3D11Device_CreateSamplerState(s_dev, &sd, &s_blit_smp);
    s_scale = scale_of(height);
    s_vb = make_dynamic(VB_VERTS * sizeof(Nv2aVshOutput), D3D11_BIND_VERTEX_BUFFER);
    s_vs_cb = make_dynamic(16, D3D11_BIND_CONSTANT_BUFFER);
    s_ps_cb = make_dynamic(sizeof(PsConst), D3D11_BIND_CONSTANT_BUFFER);
    s_staging = make_tex(1, DXGI_FORMAT_B8G8R8A8_UNORM, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
    make_scratch();
    s_native = make_tex(1, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
                        D3D11_USAGE_DEFAULT, 0);
    if (s_native) {
        ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_native, NULL, &s_native_srv);
        ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)s_native, NULL, &s_native_rtv);
    }
    if (!s_vs || !s_layout || !s_vb || !s_vs_cb || !s_ps_cb || !s_blit_ps || !s_blit_smp || !s_staging
        || !s_scratch_srv || !s_native_srv || !s_native_rtv)
        return 0;
    s_vb_used = VB_VERTS;                       /* the first map discards */
    for (i = 0; i < 2048; i++)
        s_ps[i].key.stage_tex = 0xFFFFFFFFu;    /* free slot */

    ID3D11DeviceContext_IASetInputLayout(s_ctx, s_layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(s_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_IASetVertexBuffers(s_ctx, 0, 1, &s_vb, &stride, &zero);
    ID3D11DeviceContext_VSSetShader(s_ctx, s_vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(s_ctx, 0, 1, &s_vs_cb);
    ID3D11DeviceContext_PSSetConstantBuffers(s_ctx, 0, 1, &s_ps_cb);
    set_viewport(0, 0, SURF_W * s_scale, SURF_H * s_scale);
    return 1;
}

/* ---- For the menu (vexx_overlay.c), which calls these on the title's thread
 * while the GPU thread is held --------------------------------------------- */

HWND vexx_d3d11_window(void) { return s_win.hwnd; }
LONG vexx_d3d11_flips(void) { return s_flips; }
void vexx_d3d11_set_aspect(float aspect) { s_aspect = aspect; s_aspect_at = (LONG64)GetTickCount64(); }
void vexx_d3d11_set_aniso(int level) { s_aniso = (UINT)level; }
void vexx_d3d11_set_fxaa(int on) { s_fxaa = on && s_fxaa_ps; }
void vexx_d3d11_set_vsync(int on) { s_vsync = on; }

/* The last frame again, with the overlays as they are now. */
void vexx_d3d11_redraw(void)
{
    if (s_win.chain)
        show(s_last.c, &s_last.s);
}

/* The last frame in miniature. */
void vexx_d3d11_thumb(uint32_t *out, int w, int h)
{
    enum { N = 4 };
    const Nv2aSurface *s = &s_last.s;
    D3D11_MAPPED_SUBRESOURCE m;
    D3D11_BOX b = { 0, 0, 0, (UINT)w * N, (UINT)h * N, 1 };
    int x, y, i, k;

    memset(out, 0, (size_t)w * h * 4);
    if (!s_last.c)
        return;
    blit(s_last.c->srv, (float)(s->pitch / s->bytes_per_pixel), 480.0f * (float)s->aa_sy, s_native_rtv,
         0, 0, (float)(w * N), (float)(h * N));
    ID3D11DeviceContext_CopySubresourceRegion(s_ctx, (ID3D11Resource *)s_staging, 0, 0, 0, 0,
                                              (ID3D11Resource *)s_native, 0, &b);
    if (FAILED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)s_staging, 0, D3D11_MAP_READ, 0, &m)))
        return;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            uint32_t sum[3] = { 0 };
            for (i = 0; i < N * N; i++) {
                const uint8_t *p = (const uint8_t *)m.pData + (size_t)(y * N + i / N) * m.RowPitch
                                 + (size_t)(x * N + i % N) * 4;
                for (k = 0; k < 3; k++)
                    sum[k] += p[k];
            }
            out[y * w + x] = 0xFF000000u | sum[2] / (N * N) << 16 | sum[1] / (N * N) << 8 | sum[0] / (N * N);
        }
    ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_staging, 0);
}

/* A loaded state: no surface drawn before belongs to it. */
void vexx_d3d11_forget(void)
{
    int i;

    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 0, NULL, NULL);
    for (i = 0; i < 16; i++) {
        RELEASE(s_color[i].rtv); RELEASE(s_color[i].srv); RELEASE(s_color[i].tex);
    }
    for (i = 0; i < 8; i++) {
        RELEASE(s_depth[i].dsv); RELEASE(s_depth[i].srv); RELEASE(s_depth[i].tex);
    }
    s_shown.c = s_last.c = NULL;
}

/* Draw with this many lines from now on. What the surfaces hold is kept;
 * depth is drawn anew every frame. */
void vexx_d3d11_set_height(int height)
{
    int i;

    if (s_scale == scale_of(height))
        return;
    s_scale = scale_of(height);
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 0, NULL, NULL);
    for (i = 0; i < 8; i++) {
        RELEASE(s_depth[i].dsv); RELEASE(s_depth[i].srv); RELEASE(s_depth[i].tex);
    }
    make_scratch();
    for (i = 0; i < 16; i++) {
        ColorSurf old = s_color[i], *c = &s_color[i];
        if (!old.tex)
            continue;
        c->rtv = NULL;
        c->srv = NULL;
        c->tex = make_tex(s_scale, DXGI_FORMAT_B8G8R8A8_UNORM,
                          D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0);
        if (c->tex) {
            ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)c->tex, NULL, &c->rtv);
            ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)c->tex, NULL, &c->srv);
            blit(old.srv, SURF_W, SURF_H, c->rtv, 0, 0, SURF_W * s_scale, SURF_H * s_scale);
        } else if (s_last.c == c) {
            s_last.c = NULL;
        }
        RELEASE(old.rtv); RELEASE(old.srv); RELEASE(old.tex);
    }
    set_viewport(0, 0, SURF_W * s_scale, SURF_H * s_scale);
}

/* Call before the guest starts. Without a usable GPU, or with
 * VEXX_RENDERER=software, the executor keeps its own rasteriser. */
void vexx_d3d11_init(void)
{
    static const Nv2aBackend backend = { d3d_clear, d3d_draw, d3d_flip };
    const char *e = getenv("VEXX_RENDERER");

    _Static_assert(sizeof(Nv2aVshOutput) == 128, "the input layout is 8 float4");
    if (e && !strcmp(e, "software"))
        return;
    if (!make_device()) {
        fprintf(stderr, "[D3D11] no usable device; using the software renderer\n");
        return;
    }
    nv2a_backend_register_with_present_sync(&backend, d3d_present_sync);
    s_stat.on = getenv("VEXX_GPU_STATS") != NULL;
    QueryPerformanceFrequency((LARGE_INTEGER *)&s_stat.freq);
    s_stat.start = ticks();
    fprintf(stderr, "[D3D11] renderer ready, %.0f lines\n", s_scale * 480.0f);
}
