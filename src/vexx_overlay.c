/* The menu over the game (F1, or both sticks pressed): save states, picture
 * and control settings and mods. F5 saves quickly, F9 loads that again.
 *
 * vexx_frame runs on the title's thread between two frames (vexx_hooks.c).
 * While the menu is open the whole game is frozen and this thread draws. When
 * the picture or the volume changes, the title runs on for a moment, very
 * slowly and without a pad, so that the change shows behind the menu. */

#define RECOMP_GENERATED_CODE
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_funcs.h"
#include "vexx_state.h"
#include "vexx_d3d11.h"
#include "vexx_input.h"

extern int xbox_FramebufferKeyDown(int vk);
extern int xbox_FramebufferKeyPresses(int vk);

/* As in xboxrecomp's xinput_xbox.h, which does not go with windows.h. */
typedef struct {
    DWORD packet;
    WORD buttons;               /* up down left right start back left-stick right-stick */
    BYTE analog[8];             /* A B X Y black white left-trigger right-trigger */
    SHORT lx, ly, rx, ry;
} Pad;
extern DWORD xbox_InputGetState(DWORD port, Pad *pad);
extern DWORD xbox_InputSetState(DWORD port, const WORD motors[2]);
extern BOOL xbox_InputIsConnected(DWORD port);

const char *vexx_tr(const char *de, const char *en)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_GERMAN ? de : en;
}
#define T vexx_tr

/* ---- Settings ----------------------------------------------------------- */

enum { O_LINES, O_WIDE, O_ANISO, O_AA, O_FULL, O_VSYNC, O_FPS, O_VOLUME, OPTIONS_PICTURE,
       O_SAFE = OPTIONS_PICTURE, O_LIVES, O_POWER, O_SPEED, OPTIONS_MODS,
       O_MOUSE = OPTIONS_MODS, O_MOUSE_SPEED, O_MOUSE_FLIP, OPTIONS };

static const struct {
    const char *key;            /* in launcher.ini; mods have none and start switched off */
    const char *de, *en, *hint_de, *hint_en;
    int n, values[6];
} k_options[OPTIONS] = {
    [O_LINES] = { "lines", "Auflösung", "Resolution", "Mehr Zeilen brauchen eine stärkere Grafikkarte",
                  "More lines need a faster graphics card", 5, { 480, 720, 1080, 1440, 2160 } },
    [O_WIDE]  = { "wide", "Bildformat", "Picture format", "Breitbild zeigt links und rechts mehr von der Welt",
                  "Widescreen shows more of the world on both sides", 2, { 0, 1 } },
    [O_ANISO] = { "aniso", "Texturfilter", "Texture filter", "Hält Böden und Wände in der Ferne scharf",
                  "Keeps distant floors and walls sharp", 3, { 1, 4, 16 } },
    [O_AA]    = { "aa", "Kantenglättung", "Anti-aliasing", "Glättet treppige Kanten (FXAA)",
                  "Smooths jagged edges (FXAA)", 2, { 0, 1 } },
    [O_FULL]  = { "screen", "Vollbild", "Full screen", "Geht auch jederzeit mit F11", "F11 does the same at any time", 2, { 0, 1 } },
    [O_VSYNC] = { "vsync", "Bildabgleich (VSync)", "Vertical sync", "Verhindert Risse im Bild, kann in 4K Bilder kosten",
                  "Stops tearing, may cost frames at 4K", 2, { 0, 1 } },
    [O_FPS]   = { "fps", "Bildrate anzeigen", "Show frame rate", "Unten rechts im Bild", "In the bottom right corner", 2, { 0, 1 } },
    [O_VOLUME] = { "volume", "Lautstärke", "Volume", "Alles zusammen; einzeln im Spiel unter Options, Sound",
                  "All of it; one by one in the game's Options, Sound", 6, { 0, 20, 40, 60, 80, 100 } },
    [O_SAFE]  = { NULL, "Unverwundbar", "Invulnerable", "Gegner richten keinen Schaden an, Abgründe schon",
                  "Enemies do no damage, falling still does", 2, { 0, 1 } },
    [O_LIVES] = { NULL, "Unendlich Leben", "Endless lives", "Ein verlorenes Leben kommt sofort zurück",
                  "A lost life comes back at once", 2, { 0, 1 } },
    [O_POWER] = { NULL, "Volle Kraft", "Full power", "Die Leiste oben rechts bleibt immer gefüllt",
                  "The bar at the top right stays full", 2, { 0, 1 } },
    [O_SPEED] = { NULL, "Spieltempo", "Game speed", "Langsamer für schwere Sprünge, schneller für lange Wege",
                  "Slower for hard jumps, faster for long ways", 6, { 50, 75, 100, 125, 150, 200 } },
    [O_MOUSE] = { "mouse", "Maus-Kamera", "Mouse camera", NULL, NULL, 2, { 0, 1 } },
    [O_MOUSE_SPEED] = { "mouse_speed", "Maustempo", "Mouse speed", NULL, NULL, 6, { 50, 75, 100, 150, 200, 300 } },
    [O_MOUSE_FLIP]  = { "mouse_flip", "Maus hoch, runter", "Mouse up, down", NULL, NULL, 2, { 0, 1 } },
};
static int s_value[OPTIONS] = { [O_LINES] = 480, [O_ANISO] = 1, [O_AA] = 1, [O_VOLUME] = 100, [O_SPEED] = 100, [O_MOUSE] = 1, [O_MOUSE_SPEED] = 100 };

float vexx_wide = 1.0f;         /* how much wider than 4:3; read in vexx_hooks.c */
static int s_peek;              /* frames the title still draws before the menu goes on */
int vexx_world;                 /* frames for which the world still counts as shown; set there */

static const char *ini_path(void)
{
    const char *e = getenv("VEXX_INI");
    return e ? e : "launcher.ini";      /* the launcher's, which starts the game next to it */
}

static int is_fullscreen(void)
{
    return !(GetWindowLongPtrA(vexx_d3d11_window(), GWL_STYLE) & WS_CAPTION);
}

static const char *option_text(int o, char *buf)
{
    int v = s_value[o];

    switch (o) {
    case O_LINES: sprintf(buf, v == 480 ? "480p, Original" : v == 1080 ? "1080p, Full HD" : v == 2160 ? "2160p, 4K" : "%dp", v); return buf;
    case O_WIDE:  return v ? "16:9" : "4:3, Original";
    case O_ANISO: sprintf(buf, "%dx", v); return v > 1 ? buf : T("Original", "Original");
    case O_MOUSE_FLIP: return v ? T("Umgekehrt", "Inverted") : T("Normal", "Normal");
    case O_VOLUME: if (!v) return T("Stumm", "Muted");  /* fall through */
    case O_MOUSE_SPEED:
    case O_SPEED: sprintf(buf, "%d %%", v); return buf;
    default:      return v ? T("An", "On") : T("Aus", "Off");
    }
}

static void apply_volume(void)
{
    extern volatile float mcpx_apu_gain;
    float v = (float)s_value[O_VOLUME] / 100.0f;
    mcpx_apu_gain = v * v;              /* closer to what an ear calls half as loud */
}

/* Before the title starts, whose first film already has sound. */
void vexx_settings(void)
{
    const char *e = getenv("VEXX_HEIGHT");
    char line[256];
    FILE *f = fopen(ini_path(), "r");
    int o, i;

    vexx_keys_reset();
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        for (o = 0; o < OPTIONS; o++) {
            size_t n = k_options[o].key ? strlen(k_options[o].key) : 0;
            if (!n)
                continue;
            if (o != O_LINES && o != O_FULL && !strncmp(line, k_options[o].key, n) && line[n] == '=')
                for (i = 0; i < k_options[o].n; i++)
                    if (atoi(line + n + 1) == k_options[o].values[i])
                        s_value[o] = k_options[o].values[i];
        }
        for (i = 0; i < VEXX_CONTROLS; i++) {
            const char *key = vexx_keys_setting(i);
            size_t n = strlen(key);
            if (!strncmp(line, key, n) && line[n] == '=')
                vexx_keys_parse(i, line + n + 1);
        }
    }
    if (f)
        fclose(f);
    if (e && atoi(e) > 480)             /* the launcher passes this one */
        s_value[O_LINES] = atoi(e);
    apply_volume();
}

/* Changes one line and keeps the others, which are the launcher's. NULL drops it. */
static void save_line(const char *key, const char *value)
{
    char keep[8192] = "", line[256];
    size_t n = strlen(key), used = 0;
    FILE *f = fopen(ini_path(), "r");

    while (f && fgets(line, sizeof line, f))
        if ((strncmp(line, key, n) || line[n] != '=') && used + strlen(line) < sizeof keep) {
            strcpy(keep + used, line);
            used += strlen(line);
        }
    if (f)
        fclose(f);
    f = fopen(ini_path(), "w");
    if (!f)
        return;
    fputs(keep, f);
    if (value)
        fprintf(f, "%s%s=%s\n", used && keep[used - 1] != '\n' ? "\n" : "", key, value);
    fclose(f);
}

static void save_setting(int o)
{
    char value[16];

    sprintf(value, "%d", s_value[o]);
    save_line(k_options[o].key, o == O_FULL ? (s_value[o] ? "full" : "window") : value);
}

static void save_key(int control)
{
    char value[96];
    save_line(vexx_keys_setting(control), vexx_keys_format(control, value, sizeof value));
}

/* Only while frozen. */
static void apply_picture(int o)
{
    if (o == O_LINES)
        vexx_d3d11_set_height(s_value[o]);
    if (o == O_ANISO)
        vexx_d3d11_set_aniso(s_value[o]);
    if (o == O_AA)
        vexx_d3d11_set_fxaa(s_value[o]);
    if (o == O_VSYNC)
        vexx_d3d11_set_vsync(s_value[o]);
    if (o == O_FULL && s_value[o] != is_fullscreen())
        PostMessageA(vexx_d3d11_window(), WM_KEYDOWN, VK_F11, 0);
    if (o == O_VOLUME)
        apply_volume();
    if (o == O_LINES || o == O_WIDE || o == O_ANISO || o == O_AA)
        s_peek = 3;
    if (o == O_VOLUME)
        s_peek = 20;
}

/* ---- Mods ---------------------------------------------------------------- */

/* Entry `key` of the title's Data\History\Game.hst, the first of its tables. */
static uint32_t history(uint32_t key)
{
    uint32_t game = MEM32(0x00246B90), list = game ? MEM32(game + 0xA8) : 0, at = list ? MEM32(list) : 0;
    uint32_t table = at && MEM32(list + 4) > at ? MEM32(at) : 0, rows = table ? MEM32(table + 4) : 0;

    return rows && rows + key * 8 <= MEM32(table + 8) ? rows + (key - 1) * 8 : 0;
}

/* Every frame: a loaded state brings its own values along. */
static void apply_mods(void)
{
    enum { LIVES = 1, POWER = 96, POWER_LIMIT = 97 };
    static int32_t lives = -1;
    uint32_t at;

    MEMF(0x00242D2C) = s_peek ? 0.01f : (float)s_value[O_SPEED] / 100.0f;  /* the title's own factor on its frame time */
    MEM32(0x00246E18) = (uint32_t)s_value[O_SAFE];        /* and its own switch, which nothing else sets */
    if ((at = history(LIVES)) != 0) {
        if (s_value[O_LIVES] && (int32_t)MEM32(at) == lives - 1)
            MEM32(at) = (uint32_t)lives;
        lives = (int32_t)MEM32(at);
    }
    if (s_value[O_POWER] && (at = history(POWER)) != 0)
        MEM32(at) = MEM32(history(POWER_LIMIT));
    vexx_wide = s_value[O_WIDE] ? 4.0f / 3.0f : 1.0f;
    /* Films and loading screens were made for 4:3. */
    vexx_d3d11_set_aspect(vexx_world ? 4.0f / 3.0f * vexx_wide : 4.0f / 3.0f);
}

/* ---- Drawing ------------------------------------------------------------- */

enum { INK = 0x04070D, TEXT = 0xE3E9ED, QUIET = 0xA3B0BA, MUTED = 0x7F8E9A, PLATE = 0x101A26, EDGE = 0x2B3946,
       MOON = 0x76C6D6, MOONLIT = 0x12323F, CLOTH = 0xDBA728, ON_CLOTH = 0x171104 };  /* the launcher's */

typedef struct {
    HDC dc;
    HBITMAP bmp;
    uint32_t *px;
    int w, h;
    float u;                    /* window pixels per unit of the layout */
    int ox, oy;                 /* of the layout's corner */
} Canvas;

static COLORREF rgb(uint32_t c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }

static int canvas_open(Canvas *c, int w, int h)
{
    BITMAPINFO bi = { .bmiHeader = { sizeof bi.bmiHeader, w, -h, 1, 32, BI_RGB } };

    c->dc = CreateCompatibleDC(NULL);
    c->bmp = CreateDIBSection(c->dc, &bi, DIB_RGB_COLORS, (void **)&c->px, NULL, 0);
    if (!c->bmp) {
        DeleteDC(c->dc);
        return 0;
    }
    SelectObject(c->dc, c->bmp);
    SetBkMode(c->dc, TRANSPARENT);
    SetStretchBltMode(c->dc, HALFTONE);
    c->w = w;
    c->h = h;
    return 1;
}

static void canvas_close(Canvas *c)
{
    DeleteDC(c->dc);
    DeleteObject(c->bmp);
}

static RECT place(const Canvas *c, float x, float y, float w, float h)
{
    RECT r = { c->ox + lrintf(x * c->u), c->oy + lrintf(y * c->u), c->ox + lrintf((x + w) * c->u), c->oy + lrintf((y + h) * c->u) };
    return r;
}

static void box(const Canvas *c, float x, float y, float w, float h, uint32_t fill, uint32_t edge)
{
    RECT r = place(c, x, y, w, h);
    HBRUSH b = CreateSolidBrush(rgb(edge));
    int t = c->u > 1.5f ? lrintf(c->u) : 1;

    FillRect(c->dc, &r, b);
    DeleteObject(b);
    InflateRect(&r, -t, -t);
    b = CreateSolidBrush(rgb(fill));
    FillRect(c->dc, &r, b);
    DeleteObject(b);
}

static void text(const Canvas *c, float x, float y, float w, float h, float size, int weight, UINT align,
                 uint32_t colour, const char *s)
{
    WCHAR ws[256];
    RECT r = place(c, x, y, w, h);
    HFONT f = CreateFontW(-lrintf(size * c->u), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
    HGDIOBJ old = SelectObject(c->dc, f);

    MultiByteToWideChar(CP_UTF8, 0, s, -1, ws, 256);
    SetTextColor(c->dc, rgb(colour));
    DrawTextW(c->dc, ws, -1, &r, align | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(c->dc, old);
    DeleteObject(f);
}

/* ---- Messages and frame rate --------------------------------------------- */

static ULONGLONG s_note_until;

static void label(int over, const char *s, int right, uint32_t colour)
{
    Canvas c = { 0 };
    RECT r;
    SIZE size = { 0 };
    WCHAR ws[256];
    HFONT f;
    int i, pad, n;

    GetClientRect(vexx_d3d11_window(), &r);
    c.u = (float)r.bottom / 720.0f;
    if (c.u < 0.5f)
        c.u = 0.5f;
    pad = lrintf(14 * c.u);
    n = MultiByteToWideChar(CP_UTF8, 0, s, -1, ws, 256) - 1;
    c.dc = CreateCompatibleDC(NULL);
    f = CreateFontW(-lrintf(16 * c.u), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
    SelectObject(c.dc, f);
    GetTextExtentPoint32W(c.dc, ws, n, &size);
    DeleteDC(c.dc);
    DeleteObject(f);
    if (!canvas_open(&c, size.cx + 2 * pad, size.cy + pad))
        return;
    box(&c, 0, 0, (float)c.w / c.u, (float)c.h / c.u, INK, EDGE);
    text(&c, 0, 0, (float)c.w / c.u, (float)c.h / c.u, 16, FW_SEMIBOLD, DT_CENTER, colour, s);
    GdiFlush();
    for (i = 0; i < c.w * c.h; i++)
        c.px[i] |= 0xFF000000u;
    vexx_d3d11_overlay(over, c.px, right ? r.right - c.w - pad : (r.right - c.w) / 2, r.bottom - c.h - pad, c.w, c.h);
    canvas_close(&c);
}

static void note(const char *s, int good)
{
    label(VEXX_OVER_NOTE, s, 0, good ? TEXT : CLOTH);
    s_note_until = GetTickCount64() + 2500;
}

static void show_fps(void)
{
    static ULONGLONG since;
    static LONG flips;
    static int shown;
    ULONGLONG now = GetTickCount64();
    char s[32];

    if (!s_value[O_FPS]) {
        if (shown)
            vexx_d3d11_overlay(VEXX_OVER_FPS, NULL, 0, 0, 0, 0);
        shown = 0;
        since = 0;
        return;
    }
    if (now - since < 500)
        return;
    if (since && now - since < 2000) {
        snprintf(s, sizeof s, "%.0f FPS", (double)(vexx_d3d11_flips() - flips) * 1000.0 / (double)(now - since));
        label(VEXX_OVER_FPS, s, 1, TEXT);
        shown = 1;
    }
    since = now;
    flips = vexx_d3d11_flips();
}

/* ---- Save states ---------------------------------------------------------- */

#define SLOTS 6                 /* the first is the quick one */
static struct { int used; SYSTEMTIME when; uint32_t thumb[VEXX_THUMB_W * VEXX_THUMB_H]; } s_slot[SLOTS];

static const char *slot_path(int i)
{
    static char path[MAX_PATH];
    const char *d = getenv("RECOMP_SAVE_DIR");

    snprintf(path, sizeof path, "%s/states", d ? d : "saves");
    CreateDirectoryA(path, NULL);
    snprintf(path + strlen(path), sizeof path - strlen(path), i ? "/slot%d.vxs" : "/quick.vxs", i);
    return path;
}

static void read_slot(int i)
{
    s_slot[i].used = vexx_state_info(slot_path(i), s_slot[i].thumb, &s_slot[i].when);
}

/* Both only while frozen; 1 when it worked. */
static int save_slot(int i)
{
    uint32_t thumb[VEXX_THUMB_W * VEXX_THUMB_H];
    const char *why;

    vexx_d3d11_thumb(thumb, VEXX_THUMB_W, VEXX_THUMB_H);
    why = vexx_state_save(slot_path(i), thumb);
    fprintf(stderr, "[STATE] save %d: %s\n", i, why ? why : "ok");
    note(why ? why : T("Gespeichert", "Saved"), !why);
    return !why;
}

static int load_slot(int i)
{
    const char *why = vexx_state_load(slot_path(i));

    fprintf(stderr, "[STATE] load %d: %s\n", i, why ? why : "ok");
    if (!why)
        vexx_d3d11_forget();
    note(why ? why : T("Geladen", "Loaded"), !why);
    return !why;
}

/* ---- The menu -------------------------------------------------------------- */

enum { PAGE_SLOTS, PAGE_PICTURE, PAGE_KEYS, PAGE_MODS, PAGES };
enum { K_UP = 1, K_DOWN = 2, K_LEFT = 4, K_RIGHT = 8, K_OK = 16, K_BACK = 32, K_PREV = 64, K_NEXT = 128, K_CLOSE = 256 };
enum { PANEL_W = 800, PANEL_H = 628, CARD_W = 234, CARD_H = 252, BUTTON_W = 113, ROW = 62 };

static struct {
    int page, at;
    int sure;                   /* the button that asks again, or -1 */
    int wait;                   /* for a new key: 1 until all are released, then 2 */
} s_menu;

/* The controls page: the mouse options, the reset button, then two columns,
 * sticks and d-pad on the left, buttons on the right. */
enum { KEYS_RESET = OPTIONS - OPTIONS_MODS, KEYS_FIRST };

static int control_of(int i)
{
    int row = (i - KEYS_FIRST) / 2;
    return (i - KEYS_FIRST) % 2 ? 4 + row : row < 8 ? 16 + row : row - 8;
}

static int items(void)
{
    return s_menu.page == PAGE_SLOTS ? SLOTS * 2 : s_menu.page == PAGE_PICTURE ? OPTIONS_PICTURE
         : s_menu.page == PAGE_KEYS ? KEYS_FIRST + VEXX_CONTROLS : OPTIONS_MODS - OPTIONS_PICTURE;
}

static int first_option(void)
{
    return s_menu.page == PAGE_PICTURE ? 0 : s_menu.page == PAGE_KEYS ? OPTIONS_MODS : OPTIONS_PICTURE;
}

/* Item i of the page. Slot buttons count along the rows, two to a slot. */
static void item_box(int i, float r[4])
{
    if (s_menu.page == PAGE_SLOTS) {
        r[0] = 32.0f + (float)(i % 6 / 2) * (CARD_W + 17) + (float)(i % 2) * (BUTTON_W + 8);
        r[1] = 80.0f + (float)(i / 6) * (CARD_H + 8) + 210;
        r[2] = BUTTON_W;
        r[3] = 32;
    } else if (s_menu.page == PAGE_KEYS && i < KEYS_FIRST) {
        r[0] = 32.0f + (float)i * 186;
        r[1] = 80;
        r[2] = 178;
        r[3] = 60;
    } else if (s_menu.page == PAGE_KEYS) {
        r[0] = 32.0f + (float)((i - KEYS_FIRST) % 2) * 372;
        r[1] = 152.0f + (float)((i - KEYS_FIRST) / 2) * 36;
        r[2] = 364;
        r[3] = 32;
    } else {
        r[0] = 32;
        r[1] = 88.0f + (float)i * ROW;
        r[2] = PANEL_W - 64;
        r[3] = ROW - 6;
    }
}

static void tab_box(int i, float r[4])
{
    r[0] = 32.0f + (float)i * 150;
    r[1] = 12;
    r[2] = 142;
    r[3] = 48;
}

static void draw_slots(const Canvas *c)
{
    BITMAPINFO bi = { .bmiHeader = { sizeof bi.bmiHeader, VEXX_THUMB_W, -VEXX_THUMB_H, 1, 32, BI_RGB } };
    char s[64];
    int i;

    for (i = 0; i < SLOTS; i++) {
        float x = 32.0f + (float)(i % 3) * (CARD_W + 17), y = 80.0f + (float)(i / 3) * (CARD_H + 8);
        RECT r = place(c, x, y, CARD_W, 176);
        if (i)
            sprintf(s, T("Platz %d", "Slot %d"), i);
        else
            strcpy(s, T("Schnellspeicher", "Quick save"));
        if (s_slot[i].used) {
            const SYSTEMTIME *w = &s_slot[i].when;
            StretchDIBits(c->dc, r.left, r.top, r.right - r.left, r.bottom - r.top, 0, 0, VEXX_THUMB_W, VEXX_THUMB_H,
                          s_slot[i].thumb, &bi, DIB_RGB_COLORS, SRCCOPY);
            text(c, x, y + 178, CARD_W, 28, 14, FW_SEMIBOLD, DT_LEFT, TEXT, s);
            sprintf(s, T("%02d.%02d.  %02d:%02d", "%02d/%02d  %02d:%02d"), w->wDay, w->wMonth, w->wHour, w->wMinute);
            text(c, x, y + 178, CARD_W, 28, 14, FW_NORMAL, DT_RIGHT, QUIET, s);
        } else {
            box(c, x, y, CARD_W, 176, PLATE, EDGE);
            text(c, x, y, CARD_W, 176, 14, FW_NORMAL, DT_CENTER, MUTED, T("Leer", "Empty"));
            text(c, x, y + 178, CARD_W, 28, 14, FW_SEMIBOLD, DT_LEFT, QUIET, s);
        }
    }
    for (i = 0; i < SLOTS * 2; i++) {
        int on = i == s_menu.at, off = i % 2 && !s_slot[i / 2].used;
        float r[4];
        item_box(i, r);
        box(c, r[0], r[1], r[2], r[3], on ? CLOTH : PLATE, on ? CLOTH : EDGE);
        text(c, r[0], r[1], r[2], r[3], 14, FW_SEMIBOLD, DT_CENTER, on ? ON_CLOTH : off ? MUTED : TEXT,
             i == s_menu.sure ? (i % 2 ? T("Sicher?", "Sure?") : T("Ersetzen?", "Replace?"))
                              : i % 2 ? T("Laden", "Load") : T("Speichern", "Save"));
    }
}

static void draw_keys(const Canvas *c)
{
    static const char *const names[VEXX_CONTROLS][2] = {
        { "Steuerkreuz hoch", "D-pad up" }, { "Steuerkreuz runter", "D-pad down" },
        { "Steuerkreuz links", "D-pad left" }, { "Steuerkreuz rechts", "D-pad right" },
        { "Start", "Start" }, { "Back", "Back" }, { "Linker Stick, Druck", "Left stick press" }, { "Rechter Stick, Druck", "Right stick press" },
        { "A", "A" }, { "B", "B" }, { "X", "X" }, { "Y", "Y" }, { "Schwarz", "Black" }, { "Weiß", "White" },
        { "Linke Schultertaste", "Left trigger" }, { "Rechte Schultertaste", "Right trigger" },
        { "Laufen: vor", "Walk: forward" }, { "Laufen: zurück", "Walk: back" }, { "Laufen: links", "Walk: left" }, { "Laufen: rechts", "Walk: right" },
        { "Kamera: hoch", "Camera: up" }, { "Kamera: runter", "Camera: down" }, { "Kamera: links", "Camera: left" }, { "Kamera: rechts", "Camera: right" },
    };
    char buf[128];
    int i;

    for (i = 0; i < items(); i++) {
        int on = i == s_menu.at, ask = on && s_menu.wait;
        float r[4];
        item_box(i, r);
        box(c, r[0], r[1], r[2], r[3], ask ? CLOTH : on ? MOONLIT : PLATE, ask ? CLOTH : on ? MOON : EDGE);
        if (i < KEYS_RESET) {
            text(c, r[0] + 12, r[1] + 6, r[2] - 24, 22, 14, FW_NORMAL, DT_LEFT, QUIET, T(k_options[OPTIONS_MODS + i].de, k_options[OPTIONS_MODS + i].en));
            text(c, r[0] + 12, r[1] + 29, r[2] - 24, 24, 16, FW_SEMIBOLD, DT_LEFT, on ? MOON : TEXT, option_text(OPTIONS_MODS + i, buf));
        } else if (i == KEYS_RESET) {
            text(c, r[0] + 12, r[1] + 6, r[2] - 24, 22, 14, FW_NORMAL, DT_LEFT, QUIET, T("Alle Tasten", "All keys"));
            text(c, r[0] + 12, r[1] + 29, r[2] - 24, 24, 16, FW_SEMIBOLD, DT_LEFT, on ? MOON : TEXT,
                 i == s_menu.sure ? T("Sicher?", "Sure?") : T("Zurücksetzen", "Reset"));
        } else {
            int k = control_of(i);
            text(c, r[0] + 12, r[1], 160, r[3], 14, FW_NORMAL, DT_LEFT, ask ? ON_CLOTH : QUIET, T(names[k][0], names[k][1]));
            text(c, r[0] + 160, r[1], r[2] - 172, r[3], 14, FW_SEMIBOLD, DT_RIGHT, ask ? ON_CLOTH : on ? MOON : TEXT,
                 ask ? T("Neue Taste drücken", "Press the new key") : vexx_keys_label(k, buf, sizeof buf));
        }
    }
}

static void draw_options(const Canvas *c)
{
    int first = first_option(), i;
    char buf[32], s[64];

    for (i = 0; i < items(); i++) {
        int on = i == s_menu.at, o = first + i;
        float r[4];
        item_box(i, r);
        box(c, r[0], r[1], r[2], r[3], on ? MOONLIT : PLATE, on ? MOON : EDGE);
        text(c, r[0] + 20, r[1] + 5, 480, 28, 17, FW_SEMIBOLD, DT_LEFT, TEXT, T(k_options[o].de, k_options[o].en));
        text(c, r[0] + 20, r[1] + 31, 520, 24, 14, FW_NORMAL, DT_LEFT, QUIET, T(k_options[o].hint_de, k_options[o].hint_en));
        snprintf(s, sizeof s, on ? "‹  %s  ›" : "%s", option_text(o, buf));
        text(c, r[0] + r[2] - 220, r[1], 200, r[3], 16, FW_SEMIBOLD, DT_RIGHT, on ? MOON : TEXT, s);
    }
    if (s_menu.page == PAGE_MODS)
        text(c, 32, 88.0f + 4 * ROW + 8, PANEL_W - 64, 24, 14, FW_NORMAL, DT_LEFT, MUTED,
             T("Jederzeit an- und ausschaltbar. Beim Beenden gehen alle Mods aus.", "Switch them on and off at any time. Closing the game turns all mods off."));
}

static void draw_menu(int w, int h)
{
    static const char *const names[PAGES][2] = { { "Spielstände", "Saves" }, { "Bild und Ton", "Picture, sound" }, { "Steuerung", "Controls" }, { "Mods", "Mods" } };
    Canvas c = { 0 };
    RECT r;
    int i, x, y;

    if (!canvas_open(&c, w, h))
        return;
    c.u = fminf((float)w / (PANEL_W + 40), (float)h / (PANEL_H + 40));
    c.ox = (w - lrintf(PANEL_W * c.u)) / 2;
    c.oy = (h - lrintf(PANEL_H * c.u)) / 2;
    box(&c, 0, 0, PANEL_W, PANEL_H, INK, EDGE);
    for (i = 0; i < PAGES; i++) {
        float t[4];
        tab_box(i, t);
        text(&c, t[0], t[1], t[2], t[3], 20, FW_SEMIBOLD, DT_LEFT, i == s_menu.page ? TEXT : MUTED, T(names[i][0], names[i][1]));
        if (i == s_menu.page)
            box(&c, t[0], t[1] + t[3] - 3, 40, 3, MOON, MOON);
    }
    text(&c, PANEL_W - 232, 12, 200, 48, 20, FW_BOLD, DT_RIGHT, CLOTH, "VEXX");
    if (s_menu.page == PAGE_SLOTS)
        draw_slots(&c);
    else if (s_menu.page == PAGE_KEYS)
        draw_keys(&c);
    else
        draw_options(&c);
    text(&c, 32, PANEL_H - 32, PANEL_W - 64, 24, 13, FW_NORMAL, DT_LEFT, MUTED,
         s_menu.wait ? T("Esc bricht ab", "Esc cancels") :
         T("Pfeiltasten wählen   Enter bestätigt   Q und E wechseln die Seite   F1 schließt",
           "Arrow keys choose   Enter confirms   Q and E change the page   F1 closes"));
    GdiFlush();
    r = place(&c, 0, 0, PANEL_W, PANEL_H);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            c.px[y * w + x] = y >= r.top && y < r.bottom && x >= r.left && x < r.right ? c.px[y * w + x] | 0xFF000000u : 0x96000000u;
    vexx_d3d11_overlay(VEXX_OVER_MENU, c.px, 0, 0, w, h);
    canvas_close(&c);
}

/* What is held on the pad and the keyboard, which plays a pad. */
static int held(void)
{
    Pad p = { 0 };
    int k = 0;

    if (xbox_InputGetState(0, &p))
        return 0;
    if ((p.buttons & 1) || p.ly > 16000) k |= K_UP;
    if ((p.buttons & 2) || p.ly < -16000) k |= K_DOWN;
    if ((p.buttons & 4) || p.lx < -16000) k |= K_LEFT;
    if ((p.buttons & 8) || p.lx > 16000) k |= K_RIGHT;
    if ((p.buttons & 16) || p.analog[0] > 30) k |= K_OK;
    if ((p.buttons & 32) || p.analog[1] > 30) k |= K_BACK;
    /* The left and right button of a pad; Q and E are them the other way round. */
    if (p.analog[4] > 30) k |= xbox_FramebufferKeyDown('E') ? K_NEXT : K_PREV;
    if (p.analog[5] > 30) k |= xbox_FramebufferKeyDown('Q') ? K_PREV : K_NEXT;
    return k;
}

static int both_sticks(void)
{
    Pad p = { 0 };
    return xbox_InputIsConnected(0) && !xbox_InputGetState(0, &p) && (p.buttons & 0xC0) == 0xC0;
}

/* Newly pressed keys; held directions repeat. */
static int pressed(void)
{
    static int last;
    static ULONGLONG next;
    ULONGLONG now = GetTickCount64();
    int k = held(), new = k & ~last;

    if (new)
        next = now + 380;
    else if ((k & (K_UP | K_DOWN | K_LEFT | K_RIGHT)) && now >= next) {
        new = k & (K_UP | K_DOWN | K_LEFT | K_RIGHT);
        next = now + 110;
    }
    last = k;
    if (xbox_FramebufferKeyPresses(VK_F1) | xbox_FramebufferKeyPresses(VK_ESCAPE))
        new |= K_CLOSE;
    return new;
}

static void change(int o, int step, int wrap)
{
    int i, n = k_options[o].n;

    for (i = 0; i < n - 1 && k_options[o].values[i] < s_value[o]; i++)
        ;
    i = wrap || n == 2 ? (i + step + n) % n : i + step < 0 ? 0 : i + step >= n ? n - 1 : i + step;
    if (s_value[o] == k_options[o].values[i])
        return;
    s_value[o] = k_options[o].values[i];
    apply_picture(o);
    if (k_options[o].key)
        save_setting(o);
}

/* The chosen item; 1 closes the menu. */
static int choose(void)
{
    int i = s_menu.at, slot = i / 2;

    if (s_menu.page == PAGE_KEYS && i >= KEYS_FIRST) {
        s_menu.wait = 1;
        return 0;
    }
    if (s_menu.page == PAGE_KEYS && i == KEYS_RESET) {
        if (s_menu.sure != i) {
            s_menu.sure = i;
            return 0;
        }
        s_menu.sure = -1;
        vexx_keys_reset();
        for (i = 0; i < VEXX_CONTROLS; i++)
            save_line(vexx_keys_setting(i), NULL);
        return 0;
    }
    if (s_menu.page != PAGE_SLOTS) {
        change(first_option() + i, 1, 1);
        return 0;
    }
    if (i % 2 && !s_slot[slot].used)
        return 0;
    if (s_menu.sure != i && s_slot[slot].used) {    /* either way something gets lost */
        s_menu.sure = i;
        return 0;
    }
    s_menu.sure = -1;
    if (i % 2)
        return load_slot(slot);
    save_slot(slot);
    read_slot(slot);
    return 0;
}

static int turn_page(int by)
{
    s_menu.page = (s_menu.page + by + PAGES) % PAGES;
    s_menu.at = 0;
    s_menu.sure = -1;
    return 1;
}

/* Waits for the new key of the chosen control; 1 when there is something to draw. */
static int catch_key(void)
{
    int vk, lost, held_down = 0, control = control_of(s_menu.at);

    for (vk = 1; vk < 256; vk++)
        held_down |= xbox_FramebufferKeyDown(vk);
    if (s_menu.wait == 1) {                 /* still the press that chose it? */
        for (vk = 1; vk < 256; vk++)
            xbox_FramebufferKeyPresses(vk);
        if (!held_down && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000))
            s_menu.wait = 2;
        return 0;
    }
    for (vk = 1; vk < 256 && !xbox_FramebufferKeyPresses(vk); vk++)
        ;
    if (vk == 256)
        return 0;
    if (vk != VK_ESCAPE) {
        lost = vexx_keys_set(control, vk);
        if (lost == -2)                     /* the menu's own keys and such */
            return 0;
        save_key(control);
        if (lost >= 0)
            save_key(lost);
    }
    s_menu.wait = 0;
    return 1;
}

/* The nearest item in the direction of an arrow key. */
static void step(int k)
{
    float a[4], b[4], best = 1e9f;
    int i, to = s_menu.at, across = k & (K_LEFT | K_RIGHT);

    item_box(s_menu.at, a);
    for (i = 0; i < items(); i++) {
        float dx, dy, way, off;
        item_box(i, b);
        dx = b[0] + b[2] / 2 - a[0] - a[2] / 2;
        dy = b[1] + b[3] / 2 - a[1] - a[3] / 2;
        way = across ? dx : dy;
        off = fabsf(across ? dy : dx);
        if (k & (K_LEFT | K_UP))
            way = -way;
        if (way > 1.0f && !(across && off > 1.0f) && way * 4 + off < best) {
            best = way * 4 + off;
            to = i;
        }
    }
    s_menu.at = to;
}

/* Where the mouse is: item, PAGES tabs as -2 - tab, or -1. */
static int mouse_at(int w, int h, POINT p)
{
    float u = fminf((float)w / (PANEL_W + 40), (float)h / (PANEL_H + 40)), r[4];
    float x = ((float)p.x - ((float)w - PANEL_W * u) / 2) / u, y = ((float)p.y - ((float)h - PANEL_H * u) / 2) / u;
    int i;

    for (i = 0; i < items() + PAGES; i++) {
        if (i < items())
            item_box(i, r);
        else
            tab_box(i - items(), r);
        if (x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3])
            return i < items() ? i : -2 - (i - items());
    }
    return -1;
}

static void menu(int again)
{
    extern volatile int usb_gamepad_asleep;
    static const WORD still[2];
    HWND wnd = vexx_d3d11_window();
    POINT p, was = { 0 };
    RECT r = { 0 };
    int w = 0, h = 0, dirty = 1, done = 0, button = 1, i;
    ULONGLONG start = GetTickCount64();

    if (!vexx_freeze())
        return;
    xbox_InputSetState(0, still);
    s_peek = 0;
    if (!again) {
        for (i = 0; i < SLOTS; i++)
            read_slot(i);
        s_menu.sure = -1;
        s_menu.wait = 0;
        vexx_keys_use(0);
        vexx_mouse_camera(0, 0, 0);
        pressed();
    }
    GetCursorPos(&was);
    while (!done) {
        int k = 0, old = s_menu.at, down;

        if (s_menu.wait) {
            dirty |= catch_key();
            pressed();                      /* that key means nothing to the menu */
            button = 1;
        } else {
            k = pressed();
        }
        if (k & (K_CLOSE | K_BACK)) {
            if (s_menu.sure < 0 || (k & K_CLOSE))
                break;
            s_menu.sure = -1;
        }
        if (k & (K_PREV | K_NEXT))
            turn_page(k & K_PREV ? -1 : 1);
        else if (k & K_OK)
            done = choose();
        else if ((k & (K_UP | K_DOWN)) || ((k & (K_LEFT | K_RIGHT)) && (s_menu.page == PAGE_SLOTS || s_menu.page == PAGE_KEYS)))
            step(k);
        else if (k & (K_LEFT | K_RIGHT))
            change(first_option() + s_menu.at, k & K_LEFT ? -1 : 1, 0);
        dirty |= k;

        GetCursorPos(&p);
        down = GetForegroundWindow() == wnd && (GetAsyncKeyState(VK_LBUTTON) & 0x8000);
        if (!done && !s_menu.wait && w && (p.x != was.x || p.y != was.y || (down && !button))) {
            POINT q = p;
            ScreenToClient(wnd, &q);
            i = mouse_at(w, h, q);
            if (i >= 0 && i != s_menu.at)
                s_menu.at = i, dirty = 1;
            if (down && !button && i != -1) {
                if (i >= 0)
                    done = choose();
                else
                    turn_page(-2 - i - s_menu.page);
                dirty = 1;
            }
        }
        was = p;
        button = down;
        if (s_menu.at != old && s_menu.sure != s_menu.at)
            s_menu.sure = -1;

        GetClientRect(wnd, &r);
        if (r.right > 0 && r.bottom > 0 && (dirty || r.right != w || r.bottom != h)) {
            w = r.right;
            h = r.bottom;
            s_value[O_FULL] = is_fullscreen();
            draw_menu(w, h);
            dirty = 0;
        }
        if (s_note_until && GetTickCount64() > s_note_until) {
            vexx_d3d11_overlay(VEXX_OVER_NOTE, NULL, 0, 0, 0, 0);
            s_note_until = 0;
        }
        apply_mods();
        vexx_d3d11_redraw();
        usb_gamepad_asleep = s_peek;
        if (s_peek) {
            vexx_thaw();
            return;
        }
        Sleep(15);
    }
    usb_gamepad_asleep = 0;
    vexx_d3d11_overlay(VEXX_OVER_MENU, NULL, 0, 0, 0, 0);
    /* The press that closed the menu must not reach the game. */
    for (start = GetTickCount64(); (held() || xbox_FramebufferKeyDown(VK_LBUTTON)) && GetTickCount64() - start < 1000;)
        Sleep(10);
    vexx_keys_use(1);
    vexx_thaw();
}

void vexx_frame(void)
{
    static ULONGLONG last;
    static int sticks;
    ULONGLONG now = GetTickCount64();
    int f1, f5, f9, both;

    if (!vexx_d3d11_window()) {
        apply_mods();
        return;                         /* software renderer: no menu */
    }
    if (!last) {
        vexx_keys_use(1);
        vexx_d3d11_set_aniso(s_value[O_ANISO]);
        vexx_d3d11_set_fxaa(s_value[O_AA]);
        vexx_d3d11_set_vsync(s_value[O_VSYNC]);
    }
    if (s_peek) {
        apply_mods();
        if (vexx_world)
            vexx_world--;
        if (s_peek == 1)
            menu(1);                    /* stays at 1 when it cannot freeze just now */
        else
            s_peek--;
        last = GetTickCount64();
        return;
    }
    f1 = xbox_FramebufferKeyPresses(VK_F1);
    f5 = xbox_FramebufferKeyPresses(VK_F5);
    f9 = xbox_FramebufferKeyPresses(VK_F9);
    if (now - last > 1000)              /* pressed during a film or while loading */
        f1 = f5 = 0;
    last = now;
    both = both_sticks();

    if (f1 || (both && !sticks)) {
        menu(0);
    } else if ((f5 || f9) && vexx_freeze()) {
        if (f5)
            save_slot(0);
        else
            load_slot(0);
        vexx_thaw();
    }
    sticks = both;
    apply_mods();
    vexx_mouse_camera(s_value[O_MOUSE] && vexx_world, s_value[O_MOUSE_SPEED], s_value[O_MOUSE_FLIP]);
    if (vexx_world)
        vexx_world--;
    show_fps();
    if (s_note_until && now > s_note_until) {
        vexx_d3d11_overlay(VEXX_OVER_NOTE, NULL, 0, 0, 0, 0);
        s_note_until = 0;
    }
    last = GetTickCount64();
}
