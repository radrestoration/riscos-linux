/*
 * rx86core.c: x86-64 RISC OS code run natively beside an ARM RISC OS (the native-call core).
 *
 * Runner-neutral: everything it needs from the program that runs the ARM code (qemu-arm-riscos
 * now, a Tarmac host later) goes through rx86host.h, which also says how the runner calls it.
 * qemu builds it into linux-user/arm (qemu/build.sh copies it there; the runner half is in
 * qemu/qemu-8.2.2-riscos-x86-native.patch, cpu_loop.c).
 *
 * Copyright (c) 2026 Andrew Youll. MIT licence (see LICENSE).
 */

/*
 * RISC OS for Linux: x86-64 programs run natively (host x86-64 only).
 *
 * A RISC OS program whose code is x86-64 machine code, loaded into RISC OS's
 * own memory by a small ARM loader (x86run), runs on the host CPU: the
 * emulated ARM side never executes it. It makes RISC OS calls through a
 * gate: its SWI wrapper switches back here, qemu has the emulated RISC OS
 * run the SWI (a stub in the program's own memory: SWI OS_CallASWI, SWI
 * NativeSupport_X86Resume), and the results go back to the native code.
 *
 *   NativeSupport_X86Enter (&5AF42): r0 = entry address, r1 = stack base,
 *     r2 = stack size, r3 = the resume stub's address, r4 = code to make
 *     executable (start), r5 = its length, r6 = the program's dynamic area
 *     number (given to it in the gate), r7 = the loader's exit stub (it
 *     removes that area and calls OS_Exit with the program's status). The native code takes over: this
 *     SWI doesn't return (the program ends with OS_Exit, through the gate)
 *     unless it fails: r0 = 0, V set.
 *   NativeSupport_X86Resume (&5AF44): in the stub, after the SWI the native
 *     code asked for; r11 carries the program's number.
 *   NativeSupport_X86Call (&5AF45), the reverse gate: ARM code (a thunk the program made,
 *     UnixLib's __x86_thunk) calls a function of the program: r10 = the function, r11 = the
 *     program's number, r9 = a word of its own, r0-r3 the arguments; returns the result in
 *     r0 (0 if the program has gone). The function runs as nested native code on the stack
 *     below where the program is parked, and may itself make SWIs. It must not block.
 *   NativeSupport_X86Spawn (&5AF46): as X86Enter, but the program runs as a Linux process of its
 *     own (a fork of this one), in memory shared with RISC OS: r8 = the program's path (it names the
 *     process), r9 = the size of a heap that follows the stack. Its SWIs come over a pipe.
 *   NativeSupport_X86ModuleLoad / X86ModuleFree (&5AF47, &5AF48): x86-64 RISC OS modules, below.
 *   NativeSupport_X86Wait (&5AF49): the loader's proxy loop for a Linux process (see rx86_watch).
 *   While native code runs, a timer (every 5 ms) makes it give the emulated side a turn (a
 *   harmless SWI), so RISC OS's interrupts, timers and callbacks are not held up by a
 *   program that computes without making SWIs.
 *
 * Needs the guest at its own addresses (identity map): the native code uses
 * RISC OS addresses as its own pointers.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <ucontext.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <sys/eventfd.h>
#include <poll.h>
#include <pthread.h>
#include <sys/mman.h>
#include <errno.h>
#include <time.h>
#include "rx86host.h"
static void rx86_start_tick(void);
#define RX86_TICK_SIG SIGVTALRM

/* ---- switching stacks ----
 * Between the runner and the native code there is only a change of stack and of the registers a C function keeps.
 * The C library's swapcontext also saves and sets the signal mask, a system call each time (two or more for each
 * crossing), which was most of what a crossing cost. The mask is left alone here: both sides run with the same
 * one. The exception is a switch made from a signal handler, where every signal is blocked (rx86_switch_out).
 * (A shadow stack would not survive this: qemu is not built to have one.) */
typedef struct { uint64_t sp; } rx86_ctx;

/* save the registers on this stack and its pointer in *save; take up the stack saved in *load */
__attribute__((visibility("hidden"))) void rx86_switch(rx86_ctx *save, const rx86_ctx *load);
__asm__(".text\n"
        ".p2align 4\n"
        ".globl rx86_switch\n"
        ".hidden rx86_switch\n"
        ".type rx86_switch, @function\n"
        "rx86_switch:\n"
        "  endbr64\n"
        "  pushq %rbp\n  pushq %rbx\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  subq $8, %rsp\n"
        "  stmxcsr (%rsp)\n"
        "  fnstcw 4(%rsp)\n"
        "  movq %rsp, (%rdi)\n"
        "  movq (%rsi), %rsp\n"
        "  ldmxcsr (%rsp)\n"
        "  fldcw 4(%rsp)\n"
        "  addq $8, %rsp\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbx\n  popq %rbp\n"
        "  ret\n"
        ".size rx86_switch, .-rx86_switch\n");

/* a new context which, when first switched to, calls fn (which must not return) on the stack ending at top */
static void rx86_ctx_make(rx86_ctx *ctx, uint64_t top, void (*fn)(void))
{
    uint64_t *sp = (uint64_t *)(uintptr_t)(top & ~15ull);
    uint32_t mxcsr;
    uint16_t fcw;
    __asm__ volatile("stmxcsr %0\n\tfnstcw %1" : "=m"(mxcsr), "=m"(fcw));
    *--sp = 0;                                  /* where fn would return to: it sees an aligned call */
    *--sp = (uint64_t)(uintptr_t)fn;
    for (int i = 0; i < 6; i++) {
        *--sp = 0;                              /* rbp, rbx, r12-r15 */
    }
    *--sp = mxcsr | (uint64_t)fcw << 32;
    ctx->sp = (uint64_t)(uintptr_t)sp;
}
#define RX86_MAX 16
enum { RX86_FREE, RX86_RUNNING, RX86_SWI, RX86_ENDED };
struct rx86_gate {              /* what the native entry point is given: in guest memory */
    uint32_t abi;               /* 2 */
    uint32_t area;              /* r6 of X86Enter */
    uint64_t guest_base;        /* 0: the guest is at its own addresses */
    uint64_t swi;               /* the guest address of the stub below (under 4GB, so a 32-bit
                                   pointer holds it: x32 programs have 32-bit pointers) */
    uint64_t reserved[4];
    uint32_t pollword;          /* a Linux process's pollword (rx86_watch) */
    uint32_t flags;             /* N, Z, C, V (as in the CPSR) after the last SWI: V is also the result */
};
/* The gate and a stub that jumps to rx86_gate_swi (a host function, perhaps above 4GB, which
   a 32-bit function pointer can't hold) are put in the program's memory, at the bottom of its
   stack region: the gate at +0, the stub at +64, the C stack above them. */
#define RX86_GATE_STUB 64
#define RX86_FIX_STUB 80        /* ARM: LDRB r2,[r1]; SWI X86Resume (touches a faulting page) */
#define RX86_ERRBLOCK 96        /* 4 bytes of error number, then the text */
#define RX86_SPIN_MS 2          /* X86Wait waits this long for a request before it lets the desktop run */
#define RX86_POLLWORD 56        /* a Linux process's pollword (in the gate: after reserved): see rx86_watch */
#define RX86_EVENT 0x80000000u  /* X86Wait's r0: the proxy's poll returned an event */
#define RX86_CHANGEDBOX 256     /* a Linux process's copy of the VDU driver's changed box (OS_ChangedBox) */
#define RX86_STACK_BELOW 288
#define RX86_NEST 4             /* nested calls from the ARM side (X86Call) */
#define RX86_CB_STACK (128 * 1024)
/* what the two processes say to each other (a program run with X86Spawn): REQ (a SWI: status = how many calls from the
   ARM side the process is inside), REPLY, EXIT; and for a call from the ARM side (X86Call) CALL (regs[0..3] the
   arguments, regs[4] the function, regs[5] the user word) and DONE (status = the result) */
enum { RXM_REQ = 1, RXM_REPLY, RXM_EXIT, RXM_CALL, RXM_DONE };
struct rx86_msg {
    uint32_t type, swi, v;
    int32_t status;
    uint32_t regs[10];
};
struct rx86_frame {             /* the outer level, while an ARM-to-native call runs nested */
    int state, fixing, probing, probe_invalid, preempt;
    uint32_t swi, regs[10], out[10], out_v, fix_addr, last_fix;
    uint32_t arm_regs[16], cpsr;
};
struct rx86 {
    int state, id;
    rx86_ctx nctxs[RX86_NEST], lctxs[RX86_NEST];      /* by nesting level */
    int depth, preempt;         /* nesting level; the ARM side is running a tick's SWI */
    struct rx86_frame frames[RX86_NEST];
    uint32_t cb_fn, cb_user, cb_args[4];
    volatile int in_gate;       /* native code is between a SWI call and being parked */
    uint32_t entry, stub, exitstub, swi, regs[10], out[10], out_v;
    uint32_t stack_base, stack_size;
    int status;
    uint32_t gate_addr;        /* the gate, in guest memory */
    uint32_t area;
    int fixing;                 /* the ARM side is touching fix_addr (a native fault) */
    int probing, probe_invalid; /* ... after OS_ValidateAddress said whether it is valid */
    uint32_t fix_addr, fix_stub, last_fix;
    uint32_t errblock;          /* in the gate's page: an error block for native faults */
    /* a program run as a Linux process of its own (X86Spawn): its SWIs come over a pipe */
    int child;                  /* 1 in both processes: this program is a separate process */
    int is_child;               /* 1 in the child itself */
    pid_t pid;
    int to_peer, from_peer;     /* the pipes to the other process */
    int wimp;                   /* the process is a Wimp task (it has made Wimp_Initialise) */
    int spinning;               /* X86Wait waits for its next request a little (it made the last one soon enough) */
    int redraw;                 /* it is in a redraw loop (Wimp_RedrawWindow ... Wimp_GetRectangle): see X86Wait */
    uint32_t pollmask;          /* the mask of its last Wimp_Poll: what the proxy polls with */
    uint32_t event, event_r2;   /* an event the proxy's poll returned (0: none), kept for its next Wimp_Poll */
    uint32_t event_block[64];
    int hold;                   /* it has a redraw or a recorded message to deal with: no poll until it has */
    int watching, rearm_fd, stop_fd;    /* its watcher thread (rx86_watch), and the eventfds for it */
    pthread_t watcher;
    char name[256];              /* the program's name (the loader's, r8 of X86Spawn): the process is called this */
    int has_pend;               /* a request of the process's came while a call from the ARM side was starting: */
    struct rx86_msg pend;       /* kept here for X86Wait, which is its turn after the call */
};
static struct rx86 rx86_tab[RX86_MAX];
#define NCTX(c) ((c)->nctxs[(c)->depth])
#define LCTX(c) ((c)->lctxs[(c)->depth])
static struct rx86 *rx86_cur;

/* the flags a SWI returned, for the program to read (the gate's flags word) */
static void rx86_set_flags(struct rx86 *c, uint32_t v)
{
    ((struct rx86_gate *)rx86_g2h(c->gate_addr))->flags = v & RX86_PSR_NZCV;
}

static bool rx86_pipe_io(int fd, void *buf, size_t n, bool wr)
{
    char *b = buf;
    while (n) {
        ssize_t r = wr ? write(fd, b, n) : read(fd, b, n);
        if (r < 0 && errno == EINTR) {
            continue;
        }
        if (r <= 0) {
            return false;
        }
        b += r;
        n -= r;
    }
    return true;
}

/* the child: a call from the ARM side (X86Call) runs here, either in rx86_child_yield (the process is waiting for
   a SWI's answer) or, if the process is computing, in a SIGUSR1 handler on the program's own stack, as an interrupt
   would */
static volatile int rx86_in_yield, rx86_pending;
static int rx86_cdepth;                     /* calls from the ARM side the process is in */
static sigjmp_buf *rx86_call_jmp;           /* where a fault in the innermost one goes */

static void rx86_child_run_call(struct rx86 *c, const struct rx86_msg *in)
{
    typedef uint32_t (*cbfn)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    sigjmp_buf jb, *prev = rx86_call_jmp;
    int saved_yield = rx86_in_yield;
    int status;
    rx86_cdepth++;
    if (sigsetjmp(jb, 1) == 0) {
        rx86_call_jmp = &jb;
        status = (int)((cbfn)(uintptr_t)in->regs[4])(in->regs[0], in->regs[1], in->regs[2], in->regs[3], in->regs[5]);
    } else {                                /* it faulted: the call ends, with the error block as its result */
        status = (int)c->errblock;
    }
    rx86_call_jmp = prev;
    rx86_in_yield = saved_yield;
    rx86_cdepth--;
    struct rx86_msg d;
    memset(&d, 0, sizeof d);
    d.type = RXM_DONE;
    d.status = status;
    if (!rx86_pipe_io(c->to_peer, &d, sizeof d, true)) {
        _exit(137);
    }
}

/* calls that have been sent and not yet taken (outside rx86_child_yield) */
static void rx86_child_drain(struct rx86 *c)
{
    struct pollfd p = { c->from_peer, POLLIN, 0 };
    while (poll(&p, 1, 0) > 0 && (p.revents & POLLIN)) {
        struct rx86_msg m;
        if (!rx86_pipe_io(c->from_peer, &m, sizeof m, false)) {
            _exit(137);
        }
        if (m.type == RXM_CALL) {
            rx86_child_run_call(c, &m);
        }
    }
}

static void rx86_child_usr1(int sig)
{
    (void)sig;
    if (rx86_in_yield) {                    /* the yield loop reads it */
        rx86_pending = 1;
        return;
    }
    rx86_child_drain(rx86_cur);
}

/* the child: ask the parent (qemu, where RISC OS runs) for a SWI, and wait for its answer; calls from the ARM
   side that come meanwhile are run. Returns V. */
static uint32_t rx86_child_yield(struct rx86 *c, uint32_t swi, const uint32_t regs[10], uint32_t out[10])
{
    struct rx86_msg m;
    memset(&m, 0, sizeof m);
    m.type = RXM_REQ;
    m.swi = swi;
    m.status = rx86_cdepth;
    memcpy(m.regs, regs, sizeof m.regs);
    int saved = rx86_in_yield;
    rx86_in_yield = 1;
    if (!rx86_pipe_io(c->to_peer, &m, sizeof m, true)) {
        _exit(137);                         /* the parent has gone */
    }
    for (;;) {
        if (!rx86_pipe_io(c->from_peer, &m, sizeof m, false)) {
            _exit(137);
        }
        if (m.type == RXM_REPLY) {
            break;
        }
        if (m.type == RXM_CALL) {
            rx86_child_run_call(c, &m);
        }
    }
    memcpy(out, m.regs, sizeof m.regs);
    rx86_in_yield = saved;
    if (!saved && rx86_pending) {           /* a call came as the answer did */
        rx86_pending = 0;
        rx86_child_drain(c);
    }
    rx86_set_flags(c, m.v);
    return (m.v & RX86_PSR_V) != 0;
}

static uint32_t rx86_gate_swi(uint32_t swi, uint32_t regs[10])
{
    struct rx86 *c = rx86_cur;
    if (c->is_child) {
        uint32_t in[10];
        memcpy(in, regs, sizeof in);
        return rx86_child_yield(c, swi, in, regs);
    }
    c->in_gate = 1;                         /* the tick leaves the program alone until it is parked */
    c->swi = swi;
    c->last_fix = 0xffffffff;
    memcpy(c->regs, regs, sizeof(c->regs));
    c->state = RX86_SWI;
    rx86_switch(&NCTX(c), &LCTX(c));        /* back to qemu: run the SWI */
    c->in_gate = 0;
    memcpy(regs, c->out, sizeof(c->out));
    rx86_set_flags(c, c->out_v);
    return (c->out_v & RX86_PSR_V) != 0;
}

static void rx86_trampoline(void)
{
    struct rx86 *c = rx86_cur;
    if (c->depth > 0) {             /* a call from the ARM side */
        typedef uint32_t (*cbfn)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
        c->status = (int)((cbfn)(uintptr_t)c->cb_fn)(c->cb_args[0], c->cb_args[1], c->cb_args[2],
                                                      c->cb_args[3], c->cb_user);
    } else {
        typedef int (*entryfn)(struct rx86_gate *);
        c->status = ((entryfn)(uintptr_t)c->entry)((struct rx86_gate *)(uintptr_t)c->gate_addr);
    }
    if (c->is_child) {
        struct rx86_msg m;
        memset(&m, 0, sizeof m);
        m.type = RXM_EXIT;
        m.status = c->status;
        rx86_pipe_io(c->to_peer, &m, sizeof m, true);
        _exit(0);
    }
    c->state = RX86_ENDED;
    rx86_switch(&NCTX(c), &LCTX(c));
}

static void rx86_child_wait(struct rx86 *c);
static void rx86_cb_finish(struct rx86_arm *env, struct rx86 *c);

/* let the native code run until it wants a SWI (or ends), then have the
   guest run that SWI: registers as asked, PC at the stub */
static void rx86_dispatch(struct rx86_arm *env, struct rx86 *c);
static void rx86_watch_stop(struct rx86 *c);
static void rx86_run(struct rx86_arm *env, struct rx86 *c)
{
    rx86_cur = c;
    c->state = RX86_RUNNING;
    if (c->child) {
        rx86_child_wait(c);
    } else {
        rx86_switch(&LCTX(c), &NCTX(c));
    }
    rx86_dispatch(env, c);
}

/* the native code (or the process) has stopped, wanting a SWI or ended: have the emulated side do it */
static void rx86_dispatch(struct rx86_arm *env, struct rx86 *c)
{
    if (c->fixing && c->state == RX86_SWI) {
        /* native code faulted: have the emulated side access the address, so RISC OS's own
           abort handling maps the page (as for ARM code), then it resumes */
        rx86_arm_set_reg(env, 1, c->fix_addr);
        rx86_arm_set_reg(env, 11, c->id);
        rx86_arm_set_reg(env, 15, c->fix_stub);
        rx86_arm_set_arm_mode(env);
        rx86_arm_set_flags(env, 0);
        return;
    }
    if (c->state == RX86_ENDED && c->depth > 0) {   /* the nested call returned */
        rx86_cb_finish(env, c);
        return;
    }
    if (c->state == RX86_ENDED) {           /* returned: as OS_Exit */
        memset(c->regs, 0, sizeof(c->regs));
        c->swi = 0x11;
        c->regs[1] = 0x58454241;            /* "ABEX" */
        c->regs[2] = c->status;
    }
    for (int i = 0; i < 10; i++) {
        rx86_arm_set_reg(env, i, c->regs[i]);
    }
    rx86_arm_set_reg(env, 10, c->swi);
    rx86_arm_set_reg(env, 11, c->id);
    rx86_arm_set_reg(env, 15, c->stub);
    if ((c->swi & 0xfdffff) == 0x11) {      /* OS_Exit: the program ends: */
        rx86_arm_set_reg(env, 0, c->area);             /* the loader's exit stub removes */
        rx86_arm_set_reg(env, 2, c->regs[2]);          /* its area, then exits */
        rx86_arm_set_reg(env, 15, c->exitstub);
        c->state = RX86_FREE;
        if (c->child) {
            kill(c->pid, SIGKILL);
            waitpid(c->pid, NULL, 0);
            rx86_watch_stop(c);
            close(c->to_peer);
            close(c->from_peer);
            c->child = 0;
        }
    }
    rx86_arm_set_arm_mode(env);
    rx86_arm_set_flags(env, 0);
}

static void rx86_pw_clear(struct rx86 *c);
static void rx86_child_next(struct rx86 *c, struct rx86_msg *m);
/* the parent: wait until the child wants a SWI run, or has ended */
static void rx86_child_take(struct rx86 *c, const struct rx86_msg *m)
{
    if (m->type == RXM_REQ) {
        c->swi = m->swi;
        memcpy(c->regs, m->regs, sizeof c->regs);
        c->state = RX86_SWI;
    } else {
        if (m->type != RXM_DONE) {
            c->depth = 0;                   /* it ended: with calls from the ARM side, which are lost */
        }
        c->status = m->status;
        c->state = RX86_ENDED;
    }
    if (c->watching) {
        rx86_pw_clear(c);
    }
}

static void rx86_child_next(struct rx86 *c, struct rx86_msg *m)
{
    if (c->has_pend) {
        *m = c->pend;
        c->has_pend = 0;
    } else if (!rx86_pipe_io(c->from_peer, m, sizeof *m, false)) {
        m->type = RXM_EXIT;                 /* it died: crashed or killed */
        m->status = 137;
    }
}

static void rx86_child_wait(struct rx86 *c)
{
    struct rx86_msg m;
    rx86_child_next(c, &m);
    rx86_child_take(c, &m);
}

/* ... in a call from the ARM side: what answers it, or a SWI of the call's own. A request made before the call
   was seen (its count of calls is less than ours) is the outer level's: kept for later */
static void rx86_child_wait_nested(struct rx86 *c)
{
    struct rx86_msg m;
    for (;;) {
        if (!rx86_pipe_io(c->from_peer, &m, sizeof m, false)) {
            m.type = RXM_EXIT;
            m.status = 137;
            break;
        }
        if (m.type == RXM_REQ && m.status < c->depth) {
            c->pend = m;
            c->has_pend = 1;
            continue;
        }
        break;
    }
    rx86_child_take(c, &m);
}

/* ---- a Linux process that is a Wimp task, while it computes: the desktop goes on ----
 * The loader's proxy loop (x86run) calls NativeSupport_X86Wait. If the process has asked for a SWI, that
 * runs it as always. If not, and the process is a Wimp task, X86Wait returns at once and the loop calls
 * Wimp_Poll for the pollword only (no other event: they wait for the process's own Wimp_Poll), which lets
 * every other task run. rx86_watch, a thread, sets the pollword when the process's pipe has something
 * (a request, or the end), which is what Wimp_Poll returns for. A process that isn't a Wimp task still
 * blocks the CPU thread in X86Wait until it asks, as a program in the loader's own process does.
 */
static void rx86_pw_clear(struct rx86 *c)
{
    *(volatile uint32_t *)rx86_g2h(c->gate_addr + RX86_POLLWORD) = 0;
    uint64_t one = 1;
    if (write(c->rearm_fd, &one, sizeof one) < 0) {
        /* (the counter can't overflow in practice) */
    }
}

static void *rx86_watch(void *arg)
{
    struct rx86 *c = arg;
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, NULL);     /* RISC OS's timer signals are the CPU thread's */
    volatile uint32_t *pw = rx86_g2h(c->gate_addr + RX86_POLLWORD);
    for (;;) {
        struct pollfd p[2] = { { c->from_peer, POLLIN, 0 }, { c->stop_fd, POLLIN, 0 } };
        if (poll(p, 2, -1) < 0 && errno != EINTR) {
            break;
        }
        if (p[1].revents) {
            break;
        }
        if (p[0].revents) {                     /* a request, or the process has gone */
            *pw = 1;
            struct pollfd q[2] = { { c->rearm_fd, POLLIN, 0 }, { c->stop_fd, POLLIN, 0 } };
            do {                                /* until the CPU thread has taken it */
                if (poll(q, 2, -1) < 0 && errno != EINTR) {
                    return NULL;
                }
            } while (!q[0].revents && !q[1].revents);
            if (q[1].revents) {
                break;
            }
            uint64_t v;
            if (read(c->rearm_fd, &v, sizeof v) < 0) {
                /* (nothing to reset) */
            }
        }
    }
    return NULL;
}

static void rx86_watch_start(struct rx86 *c)
{
    c->watching = 0;
    c->rearm_fd = eventfd(0, EFD_CLOEXEC);
    c->stop_fd = eventfd(0, EFD_CLOEXEC);
    *(volatile uint32_t *)rx86_g2h(c->gate_addr + RX86_POLLWORD) = 0;
    if (c->rearm_fd >= 0 && c->stop_fd >= 0 && pthread_create(&c->watcher, NULL, rx86_watch, c) == 0) {
        c->watching = 1;
        return;
    }
    if (c->rearm_fd >= 0) close(c->rearm_fd);
    if (c->stop_fd >= 0) close(c->stop_fd);
}

static void rx86_watch_stop(struct rx86 *c)
{
    if (!c->watching) {
        return;
    }
    uint64_t one = 1;
    if (write(c->stop_fd, &one, sizeof one) < 0) {
        /* (it will see the process's pipe close) */
    }
    pthread_join(c->watcher, NULL);             /* before the area, and so the pollword, goes */
    close(c->rearm_fd);
    close(c->stop_fd);
    c->watching = 0;
    c->wimp = 0;
}

static bool rx86_is_poll(uint32_t swi)
{
    swi &= 0xfdffff;
    return swi == 0x400C7 || swi == 0x400E1;     /* Wimp_Poll, Wimp_PollIdle */
}

/* The proxy's poll is a real poll of the process's task, so what it returns is the process's: nothing else will
   give it again (but a redraw, which stays pending). Keep it, and no more polls until the process has had it. */
static void rx86_keep_event(struct rx86_arm *env, struct rx86 *c)
{
    uint32_t reason = rx86_arm_reg(env, 1), block = rx86_arm_reg(env, 3);
    if (reason == 0 || reason == 13 || !rx86_h2g_valid(rx86_g2h(block))) {
        return;                                 /* (nulls and the pollword are the proxy's own) */
    }
    c->event = reason;
    c->event_r2 = rx86_arm_reg(env, 2);          /* (a message's sender) */
    memcpy(c->event_block, rx86_g2h(block), sizeof c->event_block);
}

/* the process's Wimp_Poll, answered with the event kept: RISC OS isn't asked */
static void rx86_give_event(struct rx86 *c, const struct rx86_msg *req)
{
    struct rx86_msg m = *req;
    m.type = RXM_REPLY;
    m.v = 0;
    memcpy(rx86_g2h(req->regs[1]), c->event_block, sizeof c->event_block);
    m.regs[0] = c->event;
    m.regs[2] = c->event_r2;
    c->pollmask = req->regs[0];
    c->hold = c->event == 1 || c->event == 18;  /* Redraw_Window_Request, User_Message_Recorded */
    c->event = 0;
    if (c->watching) {
        rx86_pw_clear(c);
    }
    rx86_pipe_io(c->to_peer, &m, sizeof m, true);
}

/* NativeSupport_X86Wait (&5AF49): r0 = the program's number. Runs the process's next request, or its end
   (the stub, as X86Resume leaves: this SWI doesn't return then). If there is none and it is a Wimp task: returns
   r0 = 0, r1 = 1, r2 = the pollword's address and r3 = the mask to poll with; else waits for it.
   With bit 31 of r0 set, the proxy's poll has returned an event: r1 = its reason code, r2 = as Wimp_Poll
   returned it, r3 = the block. */
static bool riscos_x86_wait(struct rx86_arm *env)
{
    uint32_t r0 = rx86_arm_reg(env, 0), id = r0 & ~RX86_EVENT;
    struct rx86 *c = (id >= 1 && id <= RX86_MAX) ? &rx86_tab[id - 1] : NULL;
    if (!c || !c->child || c->is_child || c->state == RX86_FREE) {
        rx86_arm_set_reg(env, 0, 0);
        rx86_arm_set_flags(env, RX86_PSR_V);
        return true;
    }
    if (r0 & RX86_EVENT) {
        rx86_keep_event(env, c);
    }
    bool idle_ok = c->wimp && c->watching && !c->has_pend && !c->redraw && !c->event && !c->hold;
    if (!c->wimp && !c->has_pend) {
        /* not a Wimp task: wait for it, but not for good; RISC OS's interrupts (callbacks, timers) need the ARM side to run */
        struct pollfd p = { c->from_peer, POLLIN, 0 };
        if (poll(&p, 1, 10) <= 0) {
            rx86_arm_set_reg(env, 0, 0);
            rx86_arm_set_reg(env, 1, 0);               /* (no pollword to wait on) */
            rx86_arm_set_flags(env, 0);
            return true;
        }
    }
    if (idle_ok) {
        rx86_pw_clear(c);                       /* (then look: a request after this sets it again) */
        struct pollfd p = { c->from_peer, POLLIN, 0 };
        /* a program that makes SWIs one after another asks again within microseconds: wait a little for it, so that only a
           program that is really computing gives the machine to the Wimp (a round trip through it is up to a timer tick) */
        if (poll(&p, 1, c->spinning ? RX86_SPIN_MS : 0) <= 0) {
            c->spinning = 0;                    /* it is computing: not waiting for it again till it asks */
            rx86_arm_set_reg(env, 0, 0);
            rx86_arm_set_reg(env, 1, 1);               /* Wimp_PollIdle, for this pollword */
            rx86_arm_set_reg(env, 2, c->gate_addr + RX86_POLLWORD);
            /* the process's own mask, so that the Wimp keeps or drops for it what it would anyway; but not the
               null events (the proxy's time-out), redraws (masked, the Wimp never returns from the poll),
               open and close (delivered whatever the mask) or the pollword (the proxy's): bit 22 = r3 is one */
            rx86_arm_set_reg(env, 3, (c->pollmask & 0x000fdff0) | (1u << 22));
            rx86_arm_set_flags(env, 0);
            return true;
        }
        c->spinning = 1;
    }
    rx86_cur = c;
    c->state = RX86_RUNNING;
    struct rx86_msg m;
    rx86_child_next(c, &m);                     /* (it has something: or waits) */
    if (c->event && m.type == RXM_REQ && rx86_is_poll(m.swi) && rx86_h2g_valid(rx86_g2h(m.regs[1]))) {
        rx86_give_event(c, &m);
        rx86_arm_set_reg(env, 0, 0);
        rx86_arm_set_reg(env, 1, 0);            /* (round the loop again) */
        rx86_arm_set_flags(env, 0);
        return true;
    }
    rx86_child_take(c, &m);
    rx86_dispatch(env, c);
    return true;
}

/* the parent: the SWI is done: tell the child, with the registers the ARM side has now */
static void rx86_child_reply(struct rx86_arm *env, struct rx86 *c)
{
    struct rx86_msg m;
    memset(&m, 0, sizeof m);
    m.type = RXM_REPLY;
    for (int i = 0; i < 10; i++) {
        m.regs[i] = rx86_arm_reg(env, i);
    }
    m.v = rx86_arm_flags(env) & RX86_PSR_NZCV;
    uint32_t swi = c->swi & 0xfdffff;
    /* OS_ChangedBox returns a pointer to the kernel's own block, which the process has only as it was when it was
       started (!Paint redrew an empty box: nothing it drew showed): it is given a copy in its own memory */
    if (swi == 0x5A && !(m.v & RX86_PSR_V) && rx86_h2g_valid(rx86_g2h(m.regs[1]))) {
        memcpy(rx86_g2h(c->gate_addr + RX86_CHANGEDBOX), rx86_g2h(m.regs[1]), 20);
        m.regs[1] = c->gate_addr + RX86_CHANGEDBOX;
    }
    if (rx86_is_poll(swi)) {
        c->pollmask = c->regs[0];               /* (c->regs: as it asked) */
        c->hold = !(m.v & RX86_PSR_V) && (m.regs[0] == 1 || m.regs[0] == 18);
    } else if (swi == 0x400E7) {                /* Wimp_SendMessage: a recorded message is answered */
        c->hold = 0;
    }
    if (swi == 0x400C0 && !(m.v & RX86_PSR_V)) {               /* Wimp_Initialise: it is a Wimp task now */
        c->wimp = 1;
        c->pollmask = c->event = c->hold = 0;
    } else if (swi == 0x400DD) {                /* Wimp_CloseDown */
        c->wimp = 0;
        c->redraw = c->event = c->hold = 0;
    } else if (swi >= 0x400C8 && swi <= 0x400CA) {  /* Wimp_RedrawWindow, _UpdateWindow, _GetRectangle */
        /* The Wimp allows no Wimp_Poll until the last rectangle is done: however long the process takes over
           one, X86Wait must wait for it, or the next Wimp_GetRectangle fails */
        c->redraw = !(m.v & RX86_PSR_V) && m.regs[0] != 0;
        c->hold = 0;
    }
    rx86_pipe_io(c->to_peer, &m, sizeof m, true);
}

/* Run a program as a Linux process of its own (X86Spawn, the same arguments as X86Enter and
   r8 = the program's name, r9 = the size of a heap that follows the stack). Its memory, code to heap, is
   made shared (a memfd mapped over the dynamic area), so RISC OS sees what the program does to
   the buffers it passes to SWIs, at the same addresses. */
static void rx86_spawn_child(struct rx86_arm *env, struct rx86 *c);
static bool rx86_share(uint32_t lo, uint32_t hi, uint32_t keep, uint32_t keeplen)
{
    size_t len = hi - lo;
    int fd = memfd_create("RISC OS x86 program", MFD_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    if (ftruncate(fd, len) ||
        (keeplen && pwrite(fd, rx86_g2h(keep), keeplen, keep - lo) != (ssize_t)keeplen) ||
        mmap(rx86_g2h(lo), len, PROT_READ | PROT_WRITE | PROT_EXEC,
             MAP_SHARED | MAP_FIXED, fd, 0) == MAP_FAILED) {
        close(fd);
        return false;
    }
    close(fd);
    return true;
}

/* the gate, its stub, the fault stub and the error block, in the bottom of a program's (or module's)
   stack region: guest memory, so a 32-bit pointer reaches them */
static void rx86_make_gate(struct rx86 *c, uint32_t sbase, uint32_t heapbase, uint32_t heapsize)
{
    struct rx86_gate *g = rx86_g2h(sbase);
    uint8_t *stubp = rx86_g2h(sbase + RX86_GATE_STUB);
    uint64_t fn = (uint64_t)(uintptr_t)rx86_gate_swi;
    memset(g, 0, sizeof(*g));
    g->abi = 2;
    g->area = c->area;
    g->guest_base = rx86_guest_base();
    g->swi = sbase + RX86_GATE_STUB;
    g->reserved[1] = c->id;                         /* for UnixLib's __x86_thunk (X86Call) */
    g->reserved[2] = heapbase;                      /* a heap in the program's own memory (Spawn) */
    g->reserved[3] = heapsize;
    stubp[0] = 0x48; stubp[1] = 0xb8;               /* movabs $rx86_gate_swi, %rax */
    memcpy(stubp + 2, &fn, 8);
    stubp[10] = 0xff; stubp[11] = 0xe0;             /* jmp *%rax */
    uint32_t *fixp = rx86_g2h(sbase + RX86_FIX_STUB);
    fixp[0] = 0xe5d12000;                           /* LDRB r2, [r1] */
    fixp[1] = 0xef05af44;                           /* SWI NativeSupport_X86Resume */
    c->fix_stub = sbase + RX86_FIX_STUB;
    c->errblock = sbase + RX86_ERRBLOCK;
    c->fixing = 0;
    c->last_fix = 0xffffffff;
}

static bool riscos_x86_enter(struct rx86_arm *env, bool spawn)
{
    uint32_t entry = rx86_arm_reg(env, 0), sbase = rx86_arm_reg(env, 1), ssize = rx86_arm_reg(env, 2);
    uint32_t stub = rx86_arm_reg(env, 3), cstart = rx86_arm_reg(env, 4), clen = rx86_arm_reg(env, 5);
    struct rx86 *c = NULL;
    rx86_arm_set_reg(env, 0, 0);
    rx86_arm_set_flags(env, RX86_PSR_V);       /* failed */
    if (rx86_guest_base() != 0 || ssize < 65536) {
        return true;
    }
    for (int i = 0; i < RX86_MAX && !c; i++) {
        if (rx86_tab[i].state == RX86_FREE) {
            c = &rx86_tab[i];
            c->id = i + 1;
        }
    }
    if (!c) {
        return true;
    }
    /* (X86Spawn: r8 = the program's name, r9 = the size of a heap that follows the stack) */
    uint32_t heapsize = spawn ? rx86_arm_reg(env, 9) : 0, heapbase = heapsize ? sbase + ssize : 0;
    uint32_t nameaddr = spawn ? rx86_arm_reg(env, 8) : 0;
    if (spawn) {
        uint32_t lo = cstart & RX86_PAGE_MASK;
        uint32_t end = heapsize ? heapbase + heapsize : sbase + ssize;
        end = (end + RX86_PAGE_SIZE - 1) & RX86_PAGE_MASK;
        if (!rx86_share(lo, end, cstart, clen)) {
            return true;
        }
    }
    if (clen) {
        uint32_t lo = cstart & RX86_PAGE_MASK;
        uint32_t hi = (cstart + clen + RX86_PAGE_SIZE - 1) & RX86_PAGE_MASK;
        if (mprotect(rx86_g2h(lo), hi - lo, PROT_READ | PROT_WRITE | PROT_EXEC)) {
            return true;
        }
    }
    c->entry = entry;
    c->stub = stub;
    c->exitstub = rx86_arm_reg(env, 7);
    c->stack_base = sbase;
    c->stack_size = ssize;
    /* the gate and the stub, in the bottom of the program's stack region (guest memory, so
       a 32-bit pointer reaches them; the page is made executable for the stub) */
    c->area = rx86_arm_reg(env, 6);
    c->gate_addr = sbase;
    if (mprotect(rx86_g2h(sbase & RX86_PAGE_MASK), RX86_PAGE_SIZE,
                 PROT_READ | PROT_WRITE | PROT_EXEC)) {
        return true;
    }
    rx86_make_gate(c, sbase, heapbase, heapsize);
    rx86_ctx_make(&NCTX(c), (uint64_t)(uintptr_t)rx86_g2h(sbase) + ssize, rx86_trampoline);
    c->depth = 0;
    c->preempt = 0;
    c->child = c->is_child = 0;
    c->name[0] = 0;
    if (spawn && nameaddr && rx86_h2g_valid(rx86_g2h(nameaddr))) {
        const char *src = rx86_g2h(nameaddr);
        size_t i;
        for (i = 0; i < sizeof c->name - 1 && src[i] >= ' '; i++) {
            c->name[i] = src[i];
        }
        c->name[i] = 0;
    }
    if (spawn) {
        rx86_spawn_child(env, c);
        return true;
    }
    rx86_start_tick();
    rx86_run(env, c);
    return true;
}

/* The process is the program's, not qemu's: its name (what ps and top show, 15 characters: the
   file's name) and its command line (the path as given), set in the memory the kernel reads it from. */
/* What to call a program's process, from its RISC OS path: the name of the application it is in (the innermost
   "!Name" directory; not !Boot or !System, which hold other things' programs), or else the file's own, without the
   "!": ...Apps.!OpenTTD.openttd is OpenTTD, ...Apps.!NetSurf.!RunImage is NetSurf. A guess. */
static void rx86_short_name(const char *path, char *out, size_t room)
{
    const char *from = path, *app = NULL, *p;
    size_t applen = 0;
    for (p = path; *p; p++) {
        if ((*p == '.' || *p == ':') && p[1]) {     /* (from .. p is a directory, or the filing system) */
            size_t len = p - from;
            if (len > 1 && *from == '!' && !(len == 5 && !strncasecmp(from, "!Boot", 5))
                && !(len == 7 && !strncasecmp(from, "!System", 7))) {
                app = from;
                applen = len;
            }
            from = p + 1;
        }
    }
    if (app) {
        from = app;
    }
    size_t len = app ? applen : strlen(from);
    if (len > 1 && *from == '!') {
        from++;
        len--;
    }
    snprintf(out, room, "%.*s", (int)len, from);
}

static void rx86_name_process(struct rx86 *c)
{
    if (!c->name[0]) {
        return;
    }
    char base[64];
    rx86_short_name(c->name, base, sizeof base);
    prctl(PR_SET_NAME, (unsigned long)base, 0, 0, 0);
    /* the argument area: /proc/self/stat's fields 48 and 49 are its start and end */
    int fd = open("/proc/self/stat", O_RDONLY);   /* (no stdio: no allocation in a forked child) */
    if (fd < 0) {
        return;
    }
    char buf[2048];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) {
        return;
    }
    buf[n] = 0;
    char *q = strrchr(buf, ')');
    unsigned long long vals[52];
    int k = 0;
    if (q) {
        q += 2;                                 /* the state, field 3 */
        char *tok = q;
        for (int field = 3; field <= 49 && tok && *tok; field++) {
            char *next = strchr(tok, ' ');
            if (field >= 48) {
                vals[field] = strtoull(tok, NULL, 10);
                k++;
            }
            tok = next ? next + 1 : NULL;
        }
    }
    if (k == 2 && vals[49] > vals[48] && vals[49] - vals[48] < 65536) {
        char *a = (char *)(uintptr_t)vals[48];
        size_t room = vals[49] - vals[48];
        memset(a, 0, room);
        snprintf(a, room, "%s (RISC OS x86-64 task: %s)", base, c->name);
    }
}

static void rx86_spawn_child(struct rx86_arm *env, struct rx86 *c)
{
    int p2c[2], c2p[2];
    if (pipe(p2c) || pipe(c2p)) {
        c->state = RX86_FREE;
        rx86_arm_set_reg(env, 0, 0);
        rx86_arm_set_flags(env, RX86_PSR_V);
        return;
    }
    fflush(NULL);
    /* the raw system call, not fork(): qemu's own fork handlers (RCU) refuse to run here, inside the
       CPU loop; the child only reads, writes and runs the program, none of which needs them */
    pid_t pid = syscall(SYS_fork);
    if (pid < 0) {
        c->state = RX86_FREE;
        rx86_arm_set_reg(env, 0, 0);
        rx86_arm_set_flags(env, RX86_PSR_V);
        return;
    }
    if (pid == 0) {                         /* the program */
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        close(p2c[1]);
        close(c2p[0]);
        c->child = c->is_child = 1;
        for (int i = 0; i < RX86_MAX; i++) {            /* not the other programs' pipes: the parent must see */
            if (&rx86_tab[i] != c && rx86_tab[i].child) {   /* the end of one when its process dies */
                close(rx86_tab[i].to_peer);
                close(rx86_tab[i].from_peer);
                if (rx86_tab[i].watching) {
                    close(rx86_tab[i].rearm_fd);
                    close(rx86_tab[i].stop_fd);
                }
            }
        }
        rx86_name_process(c);
        c->to_peer = c2p[1];
        c->from_peer = p2c[0];
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        rx86_cur = c;
        c->state = RX86_RUNNING;
        {
            struct sigaction sa;
            memset(&sa, 0, sizeof sa);
            sa.sa_handler = rx86_child_usr1;
            sa.sa_flags = SA_RESTART;
            sigaction(SIGUSR1, &sa, NULL);
        }
        rx86_ctx none_to_keep;
        rx86_switch(&none_to_keep, &NCTX(c));
        _exit(1);
    }
    close(p2c[0]);
    close(c2p[1]);
    c->child = 1;
    c->is_child = 0;
    c->pid = pid;
    c->to_peer = p2c[1];
    c->from_peer = c2p[0];
    c->wimp = 0;
    c->redraw = c->event = c->hold = 0;
    c->pollmask = 0;
    c->spinning = 1;
    c->has_pend = 0;
    c->state = RX86_RUNNING;
    rx86_watch_start(c);
    rx86_arm_set_reg(env, 0, c->id);                   /* back to the loader, whose proxy loop calls X86Wait */
    rx86_arm_set_flags(env, 0);
}

static bool riscos_x86_resume(struct rx86_arm *env)
{
    uint32_t id = rx86_arm_reg(env, 11);
    struct rx86 *c = (id >= 1 && id <= RX86_MAX) ? &rx86_tab[id - 1] : NULL;
    if (!c || c->state != RX86_SWI) {
        return false;
    }
    if (c->preempt) {                       /* a tick's SWI is done: back to the native code */
        c->preempt = 0;
        rx86_run(env, c);
        return true;
    }
    if (c->probing) {                       /* OS_ValidateAddress for a native fault: C set = bad */
        c->probing = 0;
        c->probe_invalid = (rx86_arm_flags(env) & (RX86_PSR_C | RX86_PSR_V)) != 0;
        rx86_run(env, c);
        return true;
    }
    if (c->fixing) {                        /* the page has been touched: retry the instruction */
        c->fixing = 0;
        rx86_run(env, c);
        return true;
    }
    if (c->child) {                         /* the reply, and on to the loader's proxy loop */
        rx86_child_reply(env, c);
        c->state = RX86_RUNNING;
        if (c->depth > 0) {                 /* in a call from the ARM side: its next request, or its end */
            rx86_cur = c;
            rx86_child_wait_nested(c);
            rx86_dispatch(env, c);
        }
        return true;
    }
    for (int i = 0; i < 10; i++) {
        c->out[i] = rx86_arm_reg(env, i);
    }
    c->out_v = rx86_arm_flags(env) & RX86_PSR_NZCV;
    rx86_run(env, c);
    return true;
}


/* ---- x86-64 RISC OS modules -------------------------------------------------------------------
 * NativeSupport_X86ModuleLoad (&5AF47): the ARM shim of a module (made by x86native/modules/mkx86mod.py)
 *   r0 = the x86-64 ELF (a PIE: x32 or 64-bit) embedded in the module, r1 = its length, r2 = the base and
 *   r3 = the size of the dynamic area the shim made for it (image, then stack: at least 192K beyond the
 *   image), r4 = the area's number, r5 = the shim's resume stub (OS_CallASWI, then X86Resume).
 *   Returns r0 = the module's number (r11 for X86Call), r1 = the ELF's entry point, r2 = the gate;
 *   V set (r0 = 0) if it can't.
 * The ELF is loaded and relocated here, and the module becomes a parked native context: the program
 * isn't run; the shim calls into it with X86Call (the reverse gate), each call a nested one on the
 * module's own stack. Its SWIs go through the gate as a program's do.
 * NativeSupport_X86ModuleFree (&5AF48): r0 = the number; the module's context goes.
 */
static uint32_t rx86_le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rx86_le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rx86_le64(const uint8_t *p) { return rx86_le32(p) | (uint64_t)rx86_le32(p + 4) << 32; }

static bool rx86_elf_load(uint32_t elf, uint32_t elen, uint32_t base, uint32_t size,
                          uint32_t *span_out, uint32_t *entry_out)
{
    const uint8_t *e = rx86_g2h(elf);
    if (elen < 64 || memcmp(e, "\177ELF", 4) || (e[4] != 1 && e[4] != 2) || e[5] != 1 ||
        rx86_le16(e + 18) != 62 || rx86_le16(e + 16) != 3) {
        return false;                           /* not an x86-64 ELF, or not a PIE */
    }
    bool x32 = e[4] == 1;
    uint64_t phoff = x32 ? rx86_le32(e + 28) : rx86_le64(e + 32);
    uint64_t entry = x32 ? rx86_le32(e + 24) : rx86_le64(e + 24);
    unsigned phsz = rx86_le16(e + (x32 ? 42 : 54)), phnum = rx86_le16(e + (x32 ? 44 : 56));
    if (phsz < (x32 ? 32u : 56u) || phnum == 0 || phnum > 32 || phoff + (uint64_t)phsz * phnum > elen) {
        return false;
    }
    uint64_t span = 0, dyn = 0;
    for (unsigned i = 0; i < phnum; i++) {          /* the extent first */
        const uint8_t *ph = e + phoff + (uint64_t)i * phsz;
        if (rx86_le32(ph) != 1) {
            continue;
        }
        uint64_t va = x32 ? rx86_le32(ph + 8) : rx86_le64(ph + 16);
        uint64_t ms = x32 ? rx86_le32(ph + 20) : rx86_le64(ph + 40);
        if (va + ms > span) {
            span = va + ms;
        }
    }
    span = (span + RX86_PAGE_SIZE - 1) & RX86_PAGE_MASK;
    if (!span || span + 196608 > size) {
        return false;                           /* nothing to load, or no room for the stack */
    }
    for (unsigned i = 0; i < phnum; i++) {
        const uint8_t *ph = e + phoff + (uint64_t)i * phsz;
        uint32_t type = rx86_le32(ph);
        uint64_t off = x32 ? rx86_le32(ph + 4) : rx86_le64(ph + 8);
        uint64_t va = x32 ? rx86_le32(ph + 8) : rx86_le64(ph + 16);
        uint64_t fs = x32 ? rx86_le32(ph + 16) : rx86_le64(ph + 32);
        uint64_t ms = x32 ? rx86_le32(ph + 20) : rx86_le64(ph + 40);
        if (type == 2) {
            dyn = va;
        }
        if (type != 1) {
            continue;
        }
        if (off + fs > elen || fs > ms || va + ms > span) {
            return false;
        }
        memcpy(rx86_g2h(base + va), e + off, fs);
        memset(rx86_g2h(base + va + fs), 0, ms - fs);
    }
    if (dyn) {                                  /* its relative relocations */
        uint64_t rela = 0, relasz = 0;
        const uint8_t *d = rx86_g2h(base + dyn);
        const uint8_t *dend = rx86_g2h(base + span);
        for (unsigned step = x32 ? 8 : 16; d + step <= dend; d += step) {
            uint64_t tag = x32 ? rx86_le32(d) : rx86_le64(d), val = x32 ? rx86_le32(d + 4) : rx86_le64(d + 8);
            if (!tag) {
                break;
            }
            if (tag == 7) rela = val;
            if (tag == 8) relasz = val;
        }
        unsigned rs = x32 ? 12 : 24;
        if (rela + relasz > span) {
            return false;
        }
        for (uint64_t k = 0; k + rs <= relasz; k += rs) {
            const uint8_t *r = rx86_g2h(base + rela + k);
            uint64_t roff = x32 ? rx86_le32(r) : rx86_le64(r);
            uint32_t rtype = x32 ? (rx86_le32(r + 4) & 0xff) : rx86_le32(r + 8);
            uint64_t add = x32 ? rx86_le32(r + 8) : rx86_le64(r + 16);
            if (rtype == 0) {
                continue;
            }
            if (rtype != 8 || roff + (x32 ? 4 : 8) > span) {
                return false;                   /* only RELATIVE relocations */
            }
            uint8_t *w = rx86_g2h(base + roff);
            uint32_t v = (uint32_t)(base + add);
            memcpy(w, &v, 4);
            if (!x32) {
                memset(w + 4, 0, 4);
            }
        }
    }
    *span_out = span;
    *entry_out = base + entry;
    return true;
}

static bool riscos_x86_modload(struct rx86_arm *env)
{
    uint32_t elf = rx86_arm_reg(env, 0), elen = rx86_arm_reg(env, 1), base = rx86_arm_reg(env, 2), size = rx86_arm_reg(env, 3);
    struct rx86 *c = NULL;
    rx86_arm_set_reg(env, 0, 0);
    rx86_arm_set_flags(env, RX86_PSR_V);       /* failed */
    if (rx86_guest_base() != 0 || (base & ~RX86_PAGE_MASK) || size < 262144) {
        return true;
    }
    for (int i = 0; i < RX86_MAX && !c; i++) {
        if (rx86_tab[i].state == RX86_FREE) {
            c = &rx86_tab[i];
            c->id = i + 1;
        }
    }
    uint32_t span, entry;
    if (!c || !rx86_elf_load(elf, elen, base, size, &span, &entry) ||
        mprotect(rx86_g2h(base), size, PROT_READ | PROT_WRITE | PROT_EXEC)) {
        return true;
    }
    uint32_t sbase = base + span, ssize = base + size - sbase;
    c->entry = entry;
    c->stub = rx86_arm_reg(env, 5);
    c->exitstub = 0;
    c->stack_base = sbase;
    c->stack_size = ssize;
    c->area = rx86_arm_reg(env, 4);
    c->gate_addr = sbase;
    rx86_make_gate(c, sbase, 0, 0);
    c->depth = 0;
    c->preempt = c->fixing = c->probing = 0;
    c->child = c->is_child = 0;
    c->name[0] = 0;
    /* parked "in a SWI": the stack pointer calls nest below (see riscos_x86_call) */
    NCTX(c).sp = sbase + ssize - 64;
    c->state = RX86_SWI;
    rx86_arm_set_reg(env, 0, c->id);
    rx86_arm_set_reg(env, 1, entry);
    rx86_arm_set_reg(env, 2, sbase);
    rx86_arm_set_flags(env, 0);
    return true;
}

static bool riscos_x86_modfree(struct rx86_arm *env)
{
    uint32_t id = rx86_arm_reg(env, 0);
    if (id >= 1 && id <= RX86_MAX && rx86_tab[id - 1].state == RX86_SWI && rx86_tab[id - 1].depth == 0) {
        rx86_tab[id - 1].state = RX86_FREE;
    }
    return true;
}

/* NativeSupport_X86Call: ARM code calls a function of the program (the reverse gate). The ARM
   state at the SWI is kept; the function runs nested, on the stack below the one the program is
   parked on (it is parked in a SWI or a tick, its context saved), and when it returns the ARM state
   is put back with r0 = the result. Its own SWIs are run by the ARM side as any program's are. */
static void rx86_frame_save(struct rx86_arm *env, struct rx86 *c)
{
    struct rx86_frame *f = &c->frames[c->depth];
    f->state = c->state; f->fixing = c->fixing; f->probing = c->probing;
    f->probe_invalid = c->probe_invalid; f->preempt = c->preempt;
    f->swi = c->swi; f->out_v = c->out_v; f->fix_addr = c->fix_addr; f->last_fix = c->last_fix;
    memcpy(f->regs, c->regs, sizeof f->regs);
    memcpy(f->out, c->out, sizeof f->out);
    for (int i = 0; i < 16; i++) {
        f->arm_regs[i] = rx86_arm_reg(env, i);
    }
    f->cpsr = rx86_arm_flags(env);
}

/* X86Call for a program that is a Linux process: the same, but the call is run in the process (a CALL message, and
   SIGUSR1 in case it is computing), and its SWIs and its end come back over the pipe */
static bool riscos_x86_call_child(struct rx86_arm *env, struct rx86 *c)
{
    if ((c->state != RX86_SWI && c->state != RX86_RUNNING) || c->depth + 1 >= RX86_NEST ||
        (c->has_pend && c->pend.type != RXM_REQ)) {
        rx86_arm_set_reg(env, 0, 0);
        return true;
    }
    struct rx86_msg m;
    memset(&m, 0, sizeof m);
    m.type = RXM_CALL;
    for (int i = 0; i < 4; i++) {
        m.regs[i] = rx86_arm_reg(env, i);
    }
    m.regs[4] = rx86_arm_reg(env, 10);
    m.regs[5] = rx86_arm_reg(env, 9);
    rx86_frame_save(env, c);
    c->depth++;
    if (!rx86_pipe_io(c->to_peer, &m, sizeof m, true)) {
        c->depth--;
        rx86_arm_set_reg(env, 0, 0);
        return true;
    }
    kill(c->pid, SIGUSR1);
    rx86_cur = c;
    c->state = RX86_RUNNING;
    rx86_child_wait_nested(c);
    rx86_dispatch(env, c);
    return true;
}

static bool riscos_x86_call(struct rx86_arm *env)
{
    uint32_t id = rx86_arm_reg(env, 11);
    struct rx86 *c = (id >= 1 && id <= RX86_MAX) ? &rx86_tab[id - 1] : NULL;
    if (c && c->child && !c->is_child) {
        return riscos_x86_call_child(env, c);
    }
    if (!c || c->child || c->state != RX86_SWI || c->depth + 1 >= RX86_NEST || c->fixing || c->probing) {
        rx86_arm_set_reg(env, 0, 0);           /* the program has gone, or can't take a call just now */
        return true;
    }
    rx86_frame_save(env, c);
    uint64_t sp = NCTX(c).sp;
    uint64_t top = (sp - 512) & ~15ull;     /* below the parked code's stack and its red zone */
    c->cb_fn = rx86_arm_reg(env, 10);
    c->cb_user = rx86_arm_reg(env, 9);
    for (int i = 0; i < 4; i++) {
        c->cb_args[i] = rx86_arm_reg(env, i);
    }
    c->depth++;
    c->state = RX86_RUNNING;
    c->fixing = c->probing = c->preempt = 0;
    c->last_fix = 0xffffffff;
    rx86_ctx_make(&NCTX(c), top, rx86_trampoline);
    rx86_run(env, c);
    return true;
}

static void rx86_cb_finish(struct rx86_arm *env, struct rx86 *c)
{
    uint32_t result = (uint32_t)c->status;
    c->depth--;
    struct rx86_frame *f = &c->frames[c->depth];
    c->state = f->state; c->fixing = f->fixing; c->probing = f->probing;
    c->probe_invalid = f->probe_invalid; c->preempt = f->preempt;
    c->swi = f->swi; c->out_v = f->out_v; c->fix_addr = f->fix_addr; c->last_fix = f->last_fix;
    memcpy(c->regs, f->regs, sizeof c->regs);
    memcpy(c->out, f->out, sizeof c->out);
    for (int i = 0; i < 16; i++) {
        rx86_arm_set_reg(env, i, f->arm_regs[i]);
    }
    rx86_arm_set_reg(env, 0, result);
    rx86_arm_set_arm_mode(env);
    rx86_arm_set_flags(env, f->cpsr);
}

/* The tick: while native code runs, every 5 ms (a timer that signals the CPU thread) it gives the
   ARM side a turn: the same as a SWI the program made (OS_ReadMonotonicTime, whose result is
   dropped), so RISC OS can take its interrupts and run its callbacks. */
static int rx86_tick_on;
bool rx86_native_signal(int sig, siginfo_t *info, void *puc);
#define RX86_TICK_NS 5000000
static void rx86_tick_handler(int sig, siginfo_t *info, void *puc)
{
    rx86_native_signal(sig, info, puc);
}

static void rx86_start_tick(void)
{
    if (rx86_tick_on) {
        return;
    }
    struct sigevent sev;
    memset(&sev, 0, sizeof sev);
    sev.sigev_notify = SIGEV_THREAD_ID;
    sev.sigev_signo = RX86_TICK_SIG;
    sev._sigev_un._tid = (pid_t)syscall(SYS_gettid);
    timer_t t;
    if (timer_create(CLOCK_MONOTONIC, &sev, &t) != 0) {
        return;
    }
    /* qemu installs its host handler only for signals the guest can have, so this one is ours:
       the tick is handled by rx86_native_signal; system calls it interrupts are restarted */
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sigfillset(&sa.sa_mask);
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sa.sa_sigaction = rx86_tick_handler;
    if (sigaction(RX86_TICK_SIG, &sa, NULL) != 0) {
        timer_delete(t);
        return;
    }
    struct itimerspec its = { { 0, RX86_TICK_NS }, { 0, RX86_TICK_NS } };
    sigset_t tick;                              /* native code takes it: in case it is blocked */
    sigemptyset(&tick);
    sigaddset(&tick, RX86_TICK_SIG);
    pthread_sigmask(SIG_UNBLOCK, &tick, NULL);
    if (timer_settime(t, 0, &its, NULL) == 0) {
        rx86_tick_on = 1;
    }
}

/* host_signal_handler (signal.c) blocks every signal in the mask it returns to, until the CPU loop
   unblocks them again: native code never gets back there, so without this it would run for good
   without the tick after any other asynchronous signal (RISC OS's own timers) hit it. */
void rx86_keep_tick(void *sigmask);
void rx86_keep_tick(void *sigmask)
{
    if (rx86_tick_on) {
        sigdelset(sigmask, RX86_TICK_SIG);
    }
    /* (and a switch into native code can come before the CPU loop unblocks the rest: its faults must still be
       delivered) */
    sigdelset(sigmask, SIGSEGV);
    sigdelset(sigmask, SIGBUS);
    sigdelset(sigmask, SIGFPE);
    sigdelset(sigmask, SIGILL);
    sigdelset(sigmask, SIGTRAP);
}

/* switch back to qemu from a signal handler, which has every signal blocked: qemu gets the mask of the code the
   signal interrupted. That mask may be all blocked too (a signal for qemu came while the native code ran: see
   rx86_keep_tick), until the CPU loop has dealt with the signal; so when resumed, the interrupted code carries on
   with the mask qemu has by then, not with the one it had (else it stays blocked, and RISC OS's own signals never
   arrive). The handler has its own mask again meanwhile. */
static void rx86_switch_out(struct rx86 *c, ucontext_t *uc)
{
    sigset_t handler, now;
    pthread_sigmask(SIG_SETMASK, &uc->uc_sigmask, &handler);
    rx86_switch(&NCTX(c), &LCTX(c));
    pthread_sigmask(SIG_SETMASK, &handler, &now);
    sigdelset(&now, RX86_TICK_SIG);
    memcpy(&uc->uc_sigmask, &now, _NSIG / 8);   /* (the size of the kernel's, in the signal frame) */
}

/*
 * A fault in native code (called from the host signal handler, on the native stack, with all
 * signals blocked). A bad memory access is first given to RISC OS: it may be a page RISC OS
 * maps when first touched, which only its abort handler can do. If the same address faults
 * again straight after, or it isn't a memory fault, RISC OS is given an error to raise
 * (OS_GenerateError), which stops the program with a message, as a fault in ARM code does.
 * (Delivering it as a Unix signal to the program's handler: not yet.)
 */
bool rx86_native_signal(int sig, siginfo_t *info, void *puc)
{
    struct rx86 *c = rx86_cur;
    if (sig == RX86_TICK_SIG && rx86_tick_on) {
        /* the tick: native code running gives the emulated side a turn (see rx86_start_tick) */
        /* (a separate process isn't ours to preempt: this thread is waiting for it. And only native code is
           preempted, whose stacks are in RISC OS's memory, below 4GB: the state is RUNNING a little before the
           switch to it) */
        ucontext_t *uc = puc;
        if (c && c->state == RX86_RUNNING && !c->in_gate && !c->child &&
            (uint64_t)uc->uc_mcontext.gregs[REG_RSP] < 0x100000000ull) {
            memset(c->regs, 0, sizeof(c->regs));
            c->swi = 0x42;                      /* OS_ReadMonotonicTime */
            c->last_fix = 0xffffffff;
            c->preempt = 1;
            c->state = RX86_SWI;
            rx86_switch_out(c, uc);             /* from the signal handler: sigreturn resumes it */
        }
        return true;
    }
    if (!c || c->state != RX86_RUNNING) {
        return false;
    }
    /* only the signals a faulting instruction raises: any other (qemu's own, to interrupt the
       CPU thread, for one) is left to qemu: it queues them until the program makes a SWI */
    if (sig != SIGSEGV && sig != SIGBUS && sig != SIGFPE && sig != SIGILL && sig != SIGTRAP) {
        return false;
    }
    if (info->si_code <= 0) {        /* sent by kill() and the like, not a fault */
        return false;
    }
    ucontext_t *uc = puc;
    uint64_t rip = uc->uc_mcontext.gregs[REG_RIP];
    uint64_t addr = (uint64_t)(uintptr_t)info->si_addr;
    /* A write to a page the runner has write-protected (qemu: because it holds translated ARM code;
       native data next to ARM code, or a program writing code it later runs through RISC OS): that
       isn't a fault of the program's. The runner unprotects it and the write is retried; this has to
       come first, or the fault is taken for the program's and ends in qemu dying of a signal it never
       handled. */
    if (sig == SIGSEGV && info->si_code == SEGV_ACCERR && (uc->uc_mcontext.gregs[REG_ERR] & 2) &&
        rx86_runner_write_fault(puc, addr, rip)) {
        return true;
    }
    if (!c->is_child && (sig == SIGSEGV || sig == SIGBUS) && info->si_code > 0 && addr >= 0x1000 && addr < 0x100000000ull &&
        (uint32_t)addr != c->last_fix) {      /* (the first page is RISC OS's zero page: the
                                                 emulated side can read it, the host can't) */
        c->last_fix = c->fix_addr = (uint32_t)addr;
        /* does RISC OS count the address as valid (its page tables: a page it maps when first
           touched is)? OS_ValidateAddress says so, without an abort if not */
        memset(c->regs, 0, sizeof(c->regs));
        c->regs[0] = (uint32_t)addr;
        c->regs[1] = (uint32_t)addr + 1;
        c->swi = 0x2003A;
        c->probing = 1;
        c->probe_invalid = 1;
        c->state = RX86_SWI;
        rx86_switch_out(c, puc);
        if (!c->probe_invalid) {
            c->fixing = 1;                  /* have the emulated side touch it, so RISC OS maps it */
            c->state = RX86_SWI;
            rx86_switch_out(c, puc);
            return true;                    /* ... and the instruction runs again */
        }
    }
    /* a handler the program registered in the gate (reserved[0], void (*)(int sig, uintptr_t
       addr, uintptr_t pc)): it is called in place of the faulting instruction, on the
       program's stack (a Unix signal handler); returning from the host handler then runs it */
    uint64_t handler = ((struct rx86_gate *)rx86_g2h(c->gate_addr))->reserved[0];
    if (handler) {
        greg_t *g = uc->uc_mcontext.gregs;
        uint64_t sp = ((uint64_t)g[REG_RSP] - 128) & ~15ull;     /* below the red zone */
        sp -= 8;
        *(uint64_t *)sp = rip;                  /* a return address: the faulting instruction */
        g[REG_RSP] = sp;
        g[REG_RDI] = sig;
        g[REG_RSI] = addr;
        g[REG_RDX] = rip;
        g[REG_RAX] = 0;
        g[REG_RIP] = handler;
        return true;
    }
    char *eb = rx86_g2h(c->errblock);
    uint32_t num = 0x1000000 + sig;
    memcpy(eb, &num, 4);
    snprintf(eb + 4, 150, "Native code fault: %s at &%llX (pc &%llX)",
             sig == SIGSEGV ? "memory access" : sig == SIGBUS ? "bus error" :
             sig == SIGFPE ? "arithmetic" : sig == SIGILL ? "illegal instruction" : "trap",
             (unsigned long long)addr, (unsigned long long)rip);
    if (c->is_child && rx86_call_jmp) {
        siglongjmp(*rx86_call_jmp, 1);      /* in a call from the ARM side: it ends, with the error block */
    }
    if (!c->is_child && c->depth > 0) {
        /* a fault in a call from the ARM side (a module's entry point, a callback): that call ends,
           with the error block as its result, so the caller gets the error and the call's frame goes */
        c->status = (int)c->errblock;
        c->state = RX86_ENDED;
        rx86_switch_out(c, puc);
        _exit(1);
    }
    memset(c->regs, 0, sizeof(c->regs));
    c->regs[0] = c->errblock;
    c->swi = 0x2B;                          /* OS_GenerateError */
    c->state = RX86_SWI;
    c->fixing = 0;
    if (c->is_child) {
        uint32_t out[10];
        rx86_child_yield(c, c->swi, c->regs, out);
    } else {
        rx86_switch_out(c, puc);
    }
    _exit(1);                               /* the error handler returned: nothing to go back to */
}


/* The NativeSupport SWIs the core owns (rx86host.h) */
bool rx86_is_native_swi(uint32_t swi)
{
    return swi >= 0x5AF42 && swi <= 0x5AF49 && swi != 0x5AF43;
}

bool rx86_native_swi(struct rx86_arm *env, uint32_t swi)
{
    switch (swi) {
    case 0x5AF42:                      /* NativeSupport_X86Enter */
        return riscos_x86_enter(env, false);
    case 0x5AF46:                      /* NativeSupport_X86Spawn */
        return riscos_x86_enter(env, true);
    case 0x5AF44:                      /* NativeSupport_X86Resume */
        return riscos_x86_resume(env);
    case 0x5AF45:                      /* NativeSupport_X86Call */
        return riscos_x86_call(env);
    case 0x5AF49:                      /* NativeSupport_X86Wait */
        return riscos_x86_wait(env);
    case 0x5AF47:                      /* NativeSupport_X86ModuleLoad */
        return riscos_x86_modload(env);
    case 0x5AF48:                      /* NativeSupport_X86ModuleFree */
        return riscos_x86_modfree(env);
    }
    return false;
}
