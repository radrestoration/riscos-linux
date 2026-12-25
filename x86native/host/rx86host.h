/*
 * rx86host.h: the native-call interface between x86-64 RISC OS code and the program that runs
 * RISC OS's ARM code (the "runner").
 *
 * x86-64 programs and modules run on the host CPU beside an unchanged 32-bit ARM RISC OS. The code
 * that does that (rx86core.c, "the core": the gate, nested calls, Linux-process programs, the tick,
 * faults, module loading) doesn't depend on how the ARM code is run. It talks to the runner only
 * through this header, so qemu-arm-riscos (today) and a Tarmac-based host (later) each supply the
 * small runner half and share the core unchanged.
 *
 * The three operations (PLAN.md, Strand 2) and how they cross this interface:
 *
 *   Enter native code   ARM code makes NativeSupport_X86Enter, _X86Spawn or _X86ModuleLoad. The
 *                       runner sees the SWI and calls rx86_native_swi(). The native code runs inside
 *                       that call, on its own stack (ucontext), until it wants a SWI or ends.
 *   SWI from native     The native code calls the gate. The core sets the ARM registers through
 *                       rx86_arm_set_reg() (r0-r9 the SWI's, r10 its number, r11 the program's
 *                       number, pc the program's resume stub: SWI OS_CallASWI, SWI
 *                       NativeSupport_X86Resume) and rx86_native_swi() returns. The runner carries on
 *                       running ARM code. When the stub's X86Resume comes, rx86_native_swi() reads
 *                       the results and switches back into the native code.
 *   Call native from    ARM code (a module's shim, a UnixLib thunk) makes NativeSupport_X86Call.
 *   ARM (callbacks in)  The function runs nested, inside rx86_native_swi(); its own SWIs go out as
 *                       above; when it returns, the ARM registers saved at the call are put back.
 *                       Callbacks from RISC OS into a program always come through small ARM
 *                       trampolines like this: RISC OS can only call ARM code.
 *
 * So native code only ever runs inside rx86_native_swi() (or the core's own signal handler), never
 * while the runner is in the middle of running ARM code. That is the rule Tarmac needs: a host calls
 * rx86_native_swi() on an SVC exit, between two tarmac_run() calls, never from a Tarmac callback.
 *
 * Addresses: the core needs the guest at its own addresses (rx86_guest_base() == 0, guest address
 * equals host address): native code uses RISC OS addresses as its own pointers. See
 * docs/abi-x86_64.md, "Identity mapping". If the runner can't give that, the entry SWIs fail
 * (r0 = 0, V set) and nothing native runs.
 *
 * Threads: the core is single-threaded; every call into it is on the runner's CPU thread.
 *
 * Copyright (c) 2026 Andrew Youll, Rad Restoration. MIT licence (see LICENSE).
 */
#ifndef RX86HOST_H
#define RX86HOST_H

#include <stdbool.h>
#include <stdint.h>
#include <signal.h>

/* ---- what the runner supplies --------------------------------------------------------------- */

/* The runner's ARM state at a NativeSupport SWI (qemu: its CPUARMState). Opaque to the core. */
struct rx86_arm;

uint32_t rx86_arm_reg(struct rx86_arm *a, int n);               /* r0-r15 */
void rx86_arm_set_reg(struct rx86_arm *a, int n, uint32_t v);   /* r15 too: where ARM code goes next */
uint32_t rx86_arm_flags(struct rx86_arm *a);                    /* N, Z, C, V (RX86_PSR_*); nothing else */
void rx86_arm_set_flags(struct rx86_arm *a, uint32_t nzcv);     /* N, Z, C, V only; mode, T untouched */
void rx86_arm_set_arm_mode(struct rx86_arm *a);                 /* clear T: the new pc is ARM code */

/* Guest (RISC OS) memory. The core works only when rx86_guest_base() is 0. */
void *rx86_g2h(uint32_t guest);                 /* a guest address as a host pointer */
bool rx86_h2g_valid(const void *host);          /* a host pointer that is inside guest memory */
uint64_t rx86_guest_base(void);                 /* 0: guest address == host address */

/* A write fault in native code that is really the runner's own (qemu write-protects pages holding
   ARM code it has translated). Called from the host signal handler, for SIGSEGV with SEGV_ACCERR
   on a write, before the core treats it as the program's: true if the runner dealt with it and the
   write can be retried. puc is the handler's ucontext. A runner with no such pages returns false. */
bool rx86_runner_write_fault(void *puc, uint64_t host_addr, uint64_t pc);

/* The flags, as in the ARM CPSR */
#define RX86_PSR_V    (1u << 28)
#define RX86_PSR_C    (1u << 29)
#define RX86_PSR_Z    (1u << 30)
#define RX86_PSR_N    (1u << 31)
#define RX86_PSR_NZCV (RX86_PSR_N | RX86_PSR_Z | RX86_PSR_C | RX86_PSR_V)

/* The guest's page size (RISC OS on Linux: 4K) */
#ifndef RX86_PAGE_SIZE
#define RX86_PAGE_SIZE 4096u
#endif
#define RX86_PAGE_MASK (~(uint32_t)(RX86_PAGE_SIZE - 1))

/* ---- what the core gives the runner ---------------------------------------------------------- */

/* The NativeSupport SWIs the core owns: X86Enter &5AF42, X86Resume &5AF44, X86Call &5AF45,
   X86Spawn &5AF46, X86ModuleLoad &5AF47, X86ModuleFree &5AF48, X86Wait &5AF49 (numbers
   provisional: NativeSupport's chunk is ROOL's). The runner calls this when ARM code makes one of
   them (swi = the number without the X bit), with the registers as the SWI left them. On return the
   ARM state is what should run next (often a new pc). Returns false if the SWI isn't the core's to
   handle (an X86Resume for no parked program, say): the runner then treats it as it would any
   unknown SWI. */
bool rx86_native_swi(struct rx86_arm *a, uint32_t swi);
bool rx86_is_native_swi(uint32_t swi);          /* one of the numbers above */

/* The runner's host signal handler calls this first, for every signal: true if the core took it
   (a fault in native code, or the tick), and the runner must do nothing more with it. */
bool rx86_native_signal(int sig, siginfo_t *info, void *puc);

/* The runner's host signal handler calls this on the signal mask it will return to, when it blocks
   signals until its CPU loop runs again: native code never gets back to that loop, so the tick has
   to stay unblocked. sigmask is a sigset_t (or the runner's equivalent with the same layout). */
void rx86_keep_tick(void *sigmask);

#endif
