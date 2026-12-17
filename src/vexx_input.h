#pragma once

#define VEXX_CONTROLS 24        /* of the pad, in the order of xboxrecomp's InputControl */

void vexx_keys_use(int own);                            /* 0: the fixed keys, for the menu */
void vexx_keys_reset(void);
int vexx_keys_set(int control, int vk);                 /* the control that lost the key, -1: none, -2: refused */
void vexx_keys_parse(int control, const char *text);    /* both as in launcher.ini */
const char *vexx_keys_format(int control, char *buf, int size);
const char *vexx_keys_setting(int control);             /* its name there */
const char *vexx_keys_label(int control, char *buf, size_t size);

/* Once a frame. speed in percent; off also gives the pointer back. */
void vexx_mouse_camera(int on, int speed, int flip);
float vexx_mouse_stick(int vertical);
