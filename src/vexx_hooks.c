/* Hand-written replacements for VEXX (Europe) functions.
 *
 * regen.sh passes this file to the recompiler, which skips generating every
 * sub_XXXXXXXX defined here. Addresses belong to the XBE with SHA-256
 * 7d321c2d7248f23c552d056c49a41a3665f51d415c25ca853c05358df0272da1. */

#define RECOMP_GENERATED_CODE
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include "recomp_funcs.h"
#include "vexx_input.h"

#define D3D_DEVICE_PTR 0x0019C668u

extern void nv2a_pb_set_semaphore_target(uint32_t guest_va);

/* D3D_BlockOnTime(fence, flags), stdcall: wait until the GPU passed a fence.
 *
 * The original either spins on the semaphore or, when far behind, patches a
 * wake-up method into the pushbuffer and sleeps on an event that the executor
 * never signals. This waits on the semaphore in both cases. */
void sub_00191EF0(void)
{
    uint32_t fence = MEM32(esp + 4);
    uint32_t device = MEM32(D3D_DEVICE_PTR);
    uint32_t semaphore = MEM32(device + 0x30);
    uint32_t newest = MEM32(device + 0x2C);

    /* Re-sent every time: a device reset moves the semaphore. */
    nv2a_pb_set_semaphore_target(semaphore);

    if (newest - fence < newest - MEM32(semaphore)) {
        ULONGLONG start = GetTickCount64();

        if (fence == newest) {      /* its release is not submitted yet */
            PUSH32(esp, 0);
            PUSH32(esp, 0x00191F1F);
            sub_00191E40();
        } else {                    /* it may be written but not kicked off */
            ecx = device;
            PUSH32(esp, 0x00191F1F);
            sub_00191CF0();
        }
        newest = MEM32(device + 0x2C);
        while (newest - fence < newest - MEM32(semaphore)) {
            if (GetTickCount64() - start > 1000) {
                static int logged;
                if (logged++ < 20)
                    fprintf(stderr, "[VEXX] fence %08X not reached (semaphore %08X, newest %08X)\n",
                            fence, MEM32(semaphore), newest);
                break;
            }
            SwitchToThread();
        }
    }
    esp += 12;                      /* return address + 2 arguments */
}

/* BOOL QueryPerformanceCounter(LARGE_INTEGER *), stdcall: rdtsc.
 *
 * The last call in the frame function, when it was called from the main loop,
 * is the one place where the title is between two frames with nothing open.
 * The menu and the save states work there (vexx_overlay.c). */
void sub_0011D591(void)
{
    extern void vexx_frame(void);
    uint64_t tsc;

    if (MEM32(esp) == 0x000115A0u && MEM32(esp + 0x14) == 0x0001E98Fu)
        vexx_frame();
    ecx = MEM32(esp + 4);
    tsc = xbox_ReadTimeStampCounter();
    edx = (uint32_t)(tsc >> 32);
    MEM32(ecx) = (uint32_t)tsc;
    MEM32(ecx + 4) = edx;
    eax = 1;
    esp += 8;                       /* return address + 1 argument */
}

/* Widescreen. A view has its horizontal field of view at +0xEC, the shape of
 * its pixels at +0xE8 (1, set by the title) and its rectangle at +0xD8. The
 * camera's own view stays as it is, because the title reads its field of view
 * back for zooming. Wider become the copy that draws (PROJECTED) and the planes
 * that decide what is out of sight. Flat scenes (fades, FLAT; menus, 6 degrees
 * from far away) get wider along with the world, vexx_d3d11.c does the rest for
 * them. Views smaller than the screen are drawn into textures and keep their
 * shape. */
#define PROJECTED 0x0024FE48u
#define FLAT      0x3FC90FDBu

static int full_size(uint32_t view)
{
    return MEM32(view + 0xE0) - MEM32(view + 0xD8) == 640 && MEM32(view + 0xE4) - MEM32(view + 0xDC) == 480;
}

static int shows_world(uint32_t view)
{
    return full_size(view) && MEM32(view + 0xEC) != FLAT && MEMF(view + 0xEC) > 0.2f;
}

static float widening(uint32_t view)
{
    extern float vexx_wide;
    extern int vexx_world;
    return shows_world(view) || (full_size(view) && vexx_world) ? vexx_wide : 1.0f;
}

static double half_height(uint32_t view)        /* tangents of half the angles */
{
    return tan(MEMF(view + 0xEC) * 0.5) * MEMF(view + 0xE8) * (MEM32(view + 0xE4) - MEM32(view + 0xDC))
           / (MEM32(view + 0xE0) - MEM32(view + 0xD8));
}

/* void vertical_fov(view in eax, float *out), stdcall. The function that sets
 * the projection calls this right after copying a view to PROJECTED. */
void sub_0001C650(void)
{
    extern int vexx_world;
    uint32_t view = eax;
    float wide = widening(view);

    if (view == PROJECTED && shows_world(view))
        vexx_world = 5;
    if (view == PROJECTED && wide != 1.0f && MEMF(view + 0xE8) == 1.0f) {
        MEMF(view + 0xEC) = (float)(2.0 * atan(tan(MEMF(view + 0xEC) * 0.5) * wide));
        MEMF(view + 0xE8) = 1.0f / wide;
        MEM32(view + 0x1B0) |= 0x73;            /* new planes, as after the title's own setter */
    }
    if (MEM32(esp) == 0x00011617u)              /* and for the original, should the option have changed */
        MEM32(MEM32(esp + 0xB4) + 0x1B0) |= 0x73;
    eax = MEM32(esp + 4);
    MEMF(eax) = (float)(2.0 * atan(half_height(view)));
    esp += 8;                                   /* return address + 1 argument */
}

/* void plane_slopes(view in esi, float *x, float *y), stdcall: 1 / tangent of
 * half the angles, kept in the view until its flag 2 asks for new ones. */
void sub_0001AAB0(void)
{
    uint32_t view = esi;

    if (MEM32(view + 0x1B0) & 2) {
        double wide = view == PROJECTED ? 1.0 : widening(view);
        MEMF(view + 0x108) = (float)(1.0 / (tan(MEMF(view + 0xEC) * 0.5) * wide));
        MEMF(view + 0x10C) = (float)(1.0 / half_height(view));
        MEM32(view + 0x1B0) &= ~2u;
    }
    eax = MEM32(esp + 4);
    MEM32(eax) = MEM32(view + 0x108);
    edx = MEM32(esp + 8);
    MEM32(edx) = MEM32(view + 0x10C);
    esp += 12;                                  /* return address + 2 arguments */
}

/* float dead_zone(float axis), cdecl: what the title makes of a stick, -1 to 1.
 * The right one of the first pad (ebx: pad) also gets the mouse, unlimited. */
void sub_0001C830(void)
{
    float v = MEMF(esp + 4), a = fabsf(v), out = a <= 0.2f ? 0.0f : a >= 0.9f ? 1.0f : (a - 0.2f) / 0.7f;

    if (v < 0.0f)
        out = -out;
    if (ebx == 0 && MEM32(esp) == 0x0001CB00u)
        out += vexx_mouse_stick(0);
    if (ebx == 0 && MEM32(esp) == 0x0001CB23u)
        out += vexx_mouse_stick(1);
    g_fp_top = (g_fp_top + 7u) & 7u;
    g_fp_stack[g_fp_top] = out;
    esp += 4;
}
