/* POSIX ucontext for the wasm32 build, what host/port/tasks.c and host/null/threads.c use of it.  A coroutine has two
 * stacks: the module's (uc_stack) and the translated C's own, which the host (host.c) keeps for each uc_stack. */
#ifndef KH1_WASM_UCONTEXT_H
#define KH1_WASM_UCONTEXT_H
#include <stddef.h>
typedef struct {
    void *ss_sp;
    size_t ss_size;
    int ss_flags;
} stack_t;
typedef struct ucontext {
    unsigned long long host_sp; /* host.c's */
    unsigned sp;
    unsigned fn;
    stack_t uc_stack;
    struct ucontext *uc_link;
} ucontext_t;
void KH1_IMPORT(kh1_ctx_make)(ucontext_t *u);
void KH1_IMPORT(kh1_ctx_switch)(ucontext_t *save, const ucontext_t *to); /* save 0: this context is not resumed */
static inline int getcontext(ucontext_t *u) { u->host_sp = 0; return 0; } /* (only ever before makecontext) */
static inline int setcontext(const ucontext_t *u) { kh1_ctx_switch(0, u); return 0; }
static inline int swapcontext(ucontext_t *save, const ucontext_t *to) { kh1_ctx_switch(save, to); return 0; }
#define makecontext(u, f, n) ((u)->fn = (unsigned)(f), kh1_ctx_make(u))
#endif
