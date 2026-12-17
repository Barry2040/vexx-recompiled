/* Save states (vexx_state.c). Main guest thread only, at the frame hook. */
#ifndef VEXX_STATE_H
#define VEXX_STATE_H
#include <windows.h>
#include <stdint.h>

#define VEXX_THUMB_W 160
#define VEXX_THUMB_H 120

int  vexx_freeze(void);     /* stop all else that runs guest code; 0 if it would not */
void vexx_thaw(void);       /* and go on, as if no time had passed */

const char *vexx_state_save(const char *path, const uint32_t *thumb);
const char *vexx_state_load(const char *path);
/* The text in the language of Windows (vexx_overlay.c). */
const char *vexx_tr(const char *de, const char *en);
int  vexx_state_info(const char *path, uint32_t *thumb, SYSTEMTIME *when);

#endif
