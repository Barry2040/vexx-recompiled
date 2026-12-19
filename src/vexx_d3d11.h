/* What the menu needs from the renderer (vexx_d3d11.c). Without a window of the
 * renderer's own (software renderer) vexx_d3d11_window is NULL and the rest
 * must not be called. */
#ifndef VEXX_D3D11_H
#define VEXX_D3D11_H
#include <windows.h>
#include <stdint.h>

enum { VEXX_OVER_MENU, VEXX_OVER_NOTE, VEXX_OVER_FPS, VEXX_OVERLAYS };

HWND vexx_d3d11_window(void);
LONG vexx_d3d11_flips(void);

/* Any time: premultiplied BGRA at a place in the window; px NULL removes it. */
void vexx_d3d11_overlay(int i, const uint32_t *px, int x, int y, int w, int h);

/* Any time. The shape of the picture counts for a moment only: call it every frame. */
void vexx_d3d11_set_aspect(float aspect);
void vexx_d3d11_set_aniso(int level);

/* Only between vexx_freeze and vexx_thaw. */
void vexx_d3d11_redraw(void);
void vexx_d3d11_thumb(uint32_t *out, int w, int h);
void vexx_d3d11_forget(void);
void vexx_d3d11_set_height(int lines);
void vexx_d3d11_set_fxaa(int on);
void vexx_d3d11_set_vsync(int on);

#endif
