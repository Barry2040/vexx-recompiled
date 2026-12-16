/* Hand-written replacements for VEXX (Europe) functions.
 *
 * regen.sh passes this file to the recompiler, which skips generating every
 * sub_XXXXXXXX defined here. Addresses belong to the XBE with SHA-256
 * 7d321c2d7248f23c552d056c49a41a3665f51d415c25ca853c05358df0272da1. */

#define RECOMP_GENERATED_CODE
#include <windows.h>
#include <stdio.h>
#include "recomp_funcs.h"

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
