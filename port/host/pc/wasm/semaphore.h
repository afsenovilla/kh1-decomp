#ifndef KH1_WASM_SEMAPHORE_H
#define KH1_WASM_SEMAPHORE_H
typedef struct { int n; } sem_t;
static inline int sem_init(sem_t *s, int shared, unsigned n) { s->n = (int)n; return 0; }
static inline int sem_post(sem_t *s) { s->n++; return 0; }
static inline int sem_wait(sem_t *s) { if (s->n <= 0) __builtin_trap(); s->n--; return 0; }
#endif
