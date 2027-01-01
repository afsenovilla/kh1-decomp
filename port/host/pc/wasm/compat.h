/* force-included in every file of the wasm32 build (tools/pc/wasm.py), which Android and 64-bit systems run */
#ifndef KH1_WASM_COMPAT_H
#define KH1_WASM_COMPAT_H
#define KH1_WASM 1
#define CLOCK_THREAD_CPUTIME_ID CLOCK_MONOTONIC
#define __builtin_return_address(n) ((void *)0) /* (the tests' logs only) */
#define KH1_IMPORT(n) __attribute__((import_module("env"), import_name(#n))) n
#endif
