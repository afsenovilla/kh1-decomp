/* POSIX ucontext for 32-bit Windows, what host/port/tasks.c and host/null/threads.c use of it: coroutines of one
 * thread, each on a stack of its own (ctx.S).  The thread's own record of its stack (the TIB's bounds and exception
 * chain) is switched with it, as Windows' fibers do. */
#ifndef KH1_WIN_UCONTEXT_H
#define KH1_WIN_UCONTEXT_H
#include <stddef.h>
typedef struct {
    void *ss_sp;
    size_t ss_size;
    int ss_flags;
} stack_t;
typedef struct ucontext {
    unsigned esp, ebx, esi, edi, ebp, eip; /* ctx.S: 0 - 20 */
    unsigned tib[4];                       /* 24: fs:0 the handlers, fs:4 / fs:8 the stack's top and limit, fs:0xE0C */
    unsigned mxcsr, fpucw;                 /* 40 */
    stack_t uc_stack;
    struct ucontext *uc_link;
} ucontext_t;
int getcontext(ucontext_t *u);
int setcontext(const ucontext_t *u);
int swapcontext(ucontext_t *save, const ucontext_t *to);
void makecontext(ucontext_t *u, void (*fn)(void), int argc, ...); /* argc 0 only */
#endif
