/* Keys the player has chosen, and the camera turned by the mouse. */

#include <windows.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "vexx_d3d11.h"
#include "vexx_input.h"

/* As in xboxrecomp's input_map.h, which does not go with windows.h. */
typedef struct { BYTE key[VEXX_CONTROLS][4], count[VEXX_CONTROLS], diagonal; } Bindings;
extern const Bindings *xbox_InputKeyboardMap;
extern void xbox_InputKeyboardBindings(Bindings *b);
extern int xbox_InputMap_BindingsParse(Bindings *b, int control, const char *text);
extern const char *xbox_InputMap_BindingsFormat(const Bindings *b, int control, char *buf, int size);
extern const char *xbox_InputMap_ControlName(int control);
extern const char *xbox_InputMap_KeyName(int vk);

extern const char *vexx_tr(const char *de, const char *en);

enum { A = 8, B = 9, X = 10 };

static Bindings s_keys;

void vexx_keys_use(int own)
{
    xbox_InputKeyboardMap = own ? &s_keys : NULL;
}

static void add(int control, int vk)
{
    s_keys.key[control][s_keys.count[control]++] = (BYTE)vk;
}

void vexx_keys_reset(void)
{
    xbox_InputKeyboardBindings(&s_keys);
    add(A, VK_SPACE);           /* what the hands reach while one is on the mouse */
    add(X, VK_LBUTTON);
    add(B, VK_RBUTTON);
}

int vexx_keys_set(int control, int vk)
{
    int c, i, lost = -1;

    if (vk == VK_F1 || vk == VK_F5 || vk == VK_F9 || vk == VK_F11 || vk == VK_ESCAPE || vk == VK_MENU
        || vk == VK_LWIN || vk == VK_RWIN || !xbox_InputMap_KeyName(vk))
        return -2;
    for (c = 0; c < VEXX_CONTROLS; c++)
        for (i = 0; i < s_keys.count[c]; i++)
            if (s_keys.key[c][i] == vk) {
                memmove(&s_keys.key[c][i], &s_keys.key[c][i + 1], (size_t)(3 - i));
                s_keys.count[c]--;
                if (c != control)
                    lost = c;
                break;
            }
    s_keys.count[control] = 0;
    add(control, vk);
    return lost;
}

void vexx_keys_parse(int control, const char *text) { xbox_InputMap_BindingsParse(&s_keys, control, text); }

const char *vexx_keys_format(int control, char *buf, int size)
{
    return xbox_InputMap_BindingsFormat(&s_keys, control, buf, size);
}

const char *vexx_keys_setting(int control)
{
    static char name[40];
    snprintf(name, sizeof name, "key_%s", xbox_InputMap_ControlName(control));
    return name;
}

const char *vexx_keys_label(int control, char *buf, size_t size)
{
    static const struct { int vk; const char *de, *en; } names[] = {
        { VK_UP, "Pfeil hoch", "Up" }, { VK_DOWN, "Pfeil runter", "Down" }, { VK_LEFT, "Pfeil links", "Left" },
        { VK_RIGHT, "Pfeil rechts", "Right" }, { VK_SPACE, "Leertaste", "Space" }, { VK_BACK, "Rücktaste", "Backspace" },
        { VK_SHIFT, "Umschalt", "Shift" }, { VK_CONTROL, "Strg", "Ctrl" }, { VK_LBUTTON, "Maus links", "Left mouse" },
        { VK_RBUTTON, "Maus rechts", "Right mouse" }, { VK_MBUTTON, "Mausrad", "Middle mouse" },
    };
    size_t n, used = 0;
    int i;

    snprintf(buf, size, "–");
    for (i = 0; i < s_keys.count[control] && used < size; i++) {
        int vk = s_keys.key[control][i];
        const char *name = xbox_InputMap_KeyName(vk);
        for (n = 0; n < sizeof names / sizeof names[0]; n++)
            if (names[n].vk == vk)
                name = vexx_tr(names[n].de, names[n].en);
        if (!name)
            name = "?";
        used += (size_t)snprintf(buf + used, size - used, "%s%c%s", i ? ", " : "", name[0] & 0x80 ? name[0] : toupper(name[0]), name + 1);
    }
    return buf;
}

/* ---- The mouse ------------------------------------------------------------- */

static float s_stick[2];

/* Past the part of the stick that the title's camera ignores, 0.3 of it. */
float vexx_mouse_stick(int vertical)
{
    float v = s_stick[vertical];
    return v > 0.0f ? 0.3f + 0.7f * v : v < 0.0f ? -0.3f + 0.7f * v : 0.0f;
}

void vexx_mouse_camera(int on, int speed, int flip)
{
    static HCURSOR arrow, none;
    static POINT was;           /* where the pointer was put */
    static int held;
    HWND wnd = vexx_d3d11_window();
    POINT p, mid;
    RECT r;

    s_stick[0] = s_stick[1] = 0.0f;
    if (!on || !wnd || GetForegroundWindow() != wnd || !GetClientRect(wnd, &r) || !GetCursorPos(&p)) {
        if (held) {
            SetClassLongPtrA(wnd, GCLP_HCURSOR, (LONG_PTR)arrow);
            ClipCursor(NULL);
        }
        held = 0;
        return;
    }
    if (held) {
        /* The title turns the camera by 160 degrees a second on a full stick
         * and takes more than a full one, so nothing limits a quick hand.
         * 100 % is a tenth of a degree per pixel. */
        float unit = (float)speed * 0.000375f;
        s_stick[0] = (float)(p.x - was.x) * unit;
        s_stick[1] = (float)(p.y - was.y) * unit * (flip ? -1.0f : 1.0f);
    } else {
        if (!none) {
            BYTE keep[128], flips[128] = { 0 };
            memset(keep, 0xFF, sizeof keep);
            none = CreateCursor(GetModuleHandleA(NULL), 0, 0, 32, 32, keep, flips);
            arrow = (HCURSOR)GetClassLongPtrA(wnd, GCLP_HCURSOR);
        }
        SetClassLongPtrA(wnd, GCLP_HCURSOR, (LONG_PTR)none);
    }
    MapWindowPoints(wnd, NULL, (POINT *)&r, 2);
    ClipCursor(&r);             /* a click must not land in another window */
    mid.x = (r.left + r.right) / 2;
    mid.y = (r.top + r.bottom) / 2;
    SetCursorPos(mid.x, mid.y);
    GetCursorPos(&was);         /* scaled screens round */
    held = 1;
}
