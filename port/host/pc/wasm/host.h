/* host.c and the Android app's part (port/android) */
#ifndef KH1_WASM_HOST_H
#define KH1_WASM_HOST_H
#include <SDL.h>
int kh1_host_main(int argc, char **argv, const char *base); /* base: the folder for kh1.cfg, the log and save/, with its / */
void kh1_host_touch(unsigned buttons, int rx, int ry, int lx, int ly); /* the touch screen's, any thread */
#ifdef __ANDROID__
void kh1_app_exit(int code);
#endif
#endif
