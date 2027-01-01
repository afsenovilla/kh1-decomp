/* libmain.so's entry in the Android app (docs/port.md "Android"): SDL2's thread runs the game (host/pc/wasm/host.c); the
 * touch controls come from the activity's view (TouchPad.java). */
#include <SDL.h>
#include <jni.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../host/pc/wasm/host.h"

/* the game ended: the activity closes and ends the process.  Java is called from a thread of its own (the game may be on a
 * stack that Java does not know), and this one waits for the end. */
static void *tell_java(void *code) {
    JNIEnv *env = SDL_AndroidGetJNIEnv();
    jobject act = env ? (jobject)SDL_AndroidGetActivity() : 0;
    jmethodID m = act ? (*env)->GetMethodID(env, (*env)->GetObjectClass(env, act), "gameEnded", "(I)V") : 0;
    if (m) (*env)->CallVoidMethod(env, act, m, (jint)(intptr_t)code);
    else _exit((int)(intptr_t)code);
    return 0;
}
void kh1_app_exit(int code) {
    pthread_t t;
    fflush(0);
    if (pthread_create(&t, 0, tell_java, (void *)(intptr_t)code)) _exit(code);
    for (;;) pause();
}

JNIEXPORT void JNICALL Java_io_github_kh1port_GameActivity_nativeTouch(JNIEnv *env, jclass c, jint buttons, jint rx, jint ry,
                                                                        jint lx, jint ly) {
    (void)env;
    (void)c;
    kh1_host_touch((unsigned)buttons, rx, ry, lx, ly);
}

int SDL_main(int argc, char **argv) {
    const char *dir = getenv("KH1_DIR");
    char p[1100];
    if (!dir) return 1;
    snprintf(p, sizeof p, "%s/output.txt", dir); /* what the game and the port print */
    if (freopen(p, "w", stdout)) {
        dup2(fileno(stdout), 2);
        setvbuf(stdout, 0, _IOLBF, 0);
    }
    snprintf(p, sizeof p, "%s/", dir);
    kh1_app_exit(kh1_host_main(argc, argv, p));
    return 0;
}
