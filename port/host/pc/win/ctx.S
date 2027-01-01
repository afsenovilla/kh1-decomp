/* ucontext.h: save and restore the callee's registers, the stack and the TIB's record of it (i386, cdecl) */
#if defined(_WIN32) && defined(__i386__)
    .text
    .globl getcontext, setcontext, swapcontext, makecontext
getcontext:
    mov 4(%esp), %eax
    call save
    xor %eax, %eax
    ret

/* the caller's caller's state into eax's context: as after its call returned */
save:
    mov 4(%esp), %edx           /* (its return address) */
    mov %edx, 20(%eax)
    lea 8(%esp), %edx
    mov %edx, 0(%eax)
    mov %ebx, 4(%eax)
    mov %esi, 8(%eax)
    mov %edi, 12(%eax)
    mov %ebp, 16(%eax)
    mov %fs:0, %edx
    mov %edx, 24(%eax)
    mov %fs:4, %edx
    mov %edx, 28(%eax)
    mov %fs:8, %edx
    mov %edx, 32(%eax)
    mov %fs:0xE0C, %edx
    mov %edx, 36(%eax)
    stmxcsr 40(%eax)
    fnstcw 44(%eax)
    ret

swapcontext:
    mov 4(%esp), %eax
    call save
    mov 8(%esp), %ecx
    jmp go
setcontext:
    mov 4(%esp), %ecx
go:
    mov 24(%ecx), %edx
    mov %edx, %fs:0
    mov 28(%ecx), %edx
    mov %edx, %fs:4
    mov 32(%ecx), %edx
    mov %edx, %fs:8
    mov 36(%ecx), %edx
    mov %edx, %fs:0xE0C
    ldmxcsr 40(%ecx)
    fldcw 44(%ecx)
    mov 4(%ecx), %ebx
    mov 8(%ecx), %esi
    mov 12(%ecx), %edi
    mov 16(%ecx), %ebp
    mov 0(%ecx), %esp
    xor %eax, %eax
    jmp *20(%ecx)

/* (a context getcontext filled; its stack in uc_stack: ss_sp at 48, ss_size at 52) */
makecontext:
    mov 4(%esp), %ecx
    mov 48(%ecx), %eax
    mov %eax, 32(%ecx)
    mov %eax, 36(%ecx)
    add 52(%ecx), %eax
    and $-16, %eax
    mov %eax, 28(%ecx)
    movl $-1, 24(%ecx)          /* no exception handlers below */
    sub $20, %eax               /* fn finds the stack as after a call: esp + 4 a multiple of 16 */
    movl $0, (%eax)
    mov %eax, 0(%ecx)
    mov 8(%esp), %edx
    mov %edx, 20(%ecx)
    movl $0, 16(%ecx)
    ret
#endif
