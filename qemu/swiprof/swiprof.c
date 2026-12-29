/*
 * swiprof: a QEMU TCG plugin that profiles RISC OS SWIs in RISC OS for
 * Linux. Built and run by `make profile` (qemu/build.sh PROFILE=1 builds
 * qemu-arm-riscos-prof, which has plugins and the hook in
 * qemu-8.2.2-riscos-swiprof.patch); see qemu/swiprof/README.md.
 *
 * For every SWI number (OS_CallAVector by vector: &10000vv; OS_Byte,
 * OS_Word and OS_SpriteOp by reason code: &2sssssrr): calls, calls whose return was never seen, calls
 * made while another call of the same SWI was open (their inclusive
 * figures are inside the outer call's too), guest instructions run inside
 * it (inclusive, and self: less the SWIs it called), and host time
 * (inclusive, self). Also guest instructions per
 * 256 bytes of code, for working out which module the time is spent in,
 * and blocks translated there (code translated again and again, because
 * data next to it is written, costs host time the counts don't show).
 * And which SWIs each SWI calls, and how often (what a C version would
 * call back into the ARM side).
 *
 * How: an SWI instruction pushes a frame (return address = the SWI + 4).
 * At the next translated block the SWI intercept has said which RISC OS
 * SWI it was (qemu_plugin_riscos_swi: OS_CallASWI(R12) resolved, and the
 * caller's r13); if it said nothing, it was a Linux system call and the
 * frame goes. A block starting at a frame's return address with the same
 * r13 ends that frame (frames above it, left by errors and such, are
 * dropped). The r13 check keeps code that runs again inside the SWI
 * (BASIC from OS_CLI from BASIC) from ending it early. Wimp_Poll, Wimp_PollIdle,
 * OS_Exit and OS_ExitAndDie switch to other code that returns elsewhere:
 * they are counted, and empty the stack.
 *
 * Instruction counts are exact for ARM code and don't depend on how fast
 * the host is; host times include QEMU's own work (translation) and any
 * native x86-64 code the SWI runs, which instruction counts can't see.
 *
 * Arguments: out=FILE (default swiprof.tsv), written every few seconds
 * and at exit. From RISC OS, SYS "OS_ReadMonotonicTime",&464F5250,N
 * ("PROF"): N=1 zeroes the counts, N=2 writes FILE now, N=3 writes
 * FILE.<r2> (a snapshot) now.
 *
 * Copyright (c) 2026 Rad Restoration. MIT licence (see LICENSE).
 */
#include <glib.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

#define MAGIC 0x464F5250u               /* "PROF" */
#define DEPTH 64

typedef struct {
    uint32_t swi;
    uint64_t calls, noret, nested, incl_ic, self_ic, incl_ns, self_ns;
    int active;
} Swi;

typedef struct {
    uint32_t page;
    uint64_t ic, trans;                 /* instructions run, blocks translated */
} Page;

typedef struct {
    uint32_t ret, sp, seq;
    Swi *s;                             /* NULL: not known yet */
    uint64_t ic0, ns0, child_ic, child_ns;
} Frame;

static uint64_t icount, tbcount;
static GHashTable *swis, *pages, *edges;  /* edges: (caller, SWI) -> calls */
static GMutex lock;
static Frame stack[DEPTH];
static int depth;
static char *outname;
static uint64_t last_dump_ns, start_ns;

static uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + t.tv_nsec;
}

static Swi *swi_get(uint32_t n)
{
    Swi *s = g_hash_table_lookup(swis, GUINT_TO_POINTER(n + 1));
    if (!s) {
        s = g_new0(Swi, 1);
        s->swi = n;
        g_hash_table_insert(swis, GUINT_TO_POINTER(n + 1), s);
    }
    return s;
}

static void drop_frame(Frame *f)
{
    if (f->s) {
        f->s->noret++;
        f->s->active--;
    }
}

static void clear_stack(void)
{
    while (depth) {
        drop_frame(&stack[--depth]);
    }
}

static gint by_ic(gconstpointer a, gconstpointer b)
{
    const Swi *x = *(Swi *const *)a, *y = *(Swi *const *)b;
    return x->incl_ic < y->incl_ic ? 1 : x->incl_ic > y->incl_ic ? -1 : 0;
}

static void dump(const char *name)
{
    char tmp[4096];
    snprintf(tmp, sizeof tmp, "%s.part", name);
    FILE *f = fopen(tmp, "w");
    if (!f) {
        return;
    }
    fprintf(f, "# swiprof\ttotal_icount\t%" PRIu64 "\ttotal_ns\t%" PRIu64
            "\ttbs\t%" PRIu64 "\n", icount, now_ns() - start_ns, tbcount);
    fprintf(f, "swi\tcalls\tnoreturn\tnested\tincl_icount\tself_icount\tincl_ns\tself_ns\n");
    GPtrArray *a = g_ptr_array_new();
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, swis);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        g_ptr_array_add(a, v);
    }
    g_ptr_array_sort(a, by_ic);
    for (guint i = 0; i < a->len; i++) {
        Swi *s = a->pdata[i];
        if (s->calls) {
            fprintf(f, "%05x\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64
                    "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\n", s->swi, s->calls,
                    s->noret, s->nested, s->incl_ic, s->self_ic, s->incl_ns,
                    s->self_ns);
        }
    }
    g_ptr_array_free(a, TRUE);
    fprintf(f, "# pages\npage\ticount\ttranslations\n");
    g_hash_table_iter_init(&it, pages);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        Page *p = v;
        if (p->ic || p->trans) {
            fprintf(f, "%08x\t%" PRIu64 "\t%" PRIu64 "\n", p->page << 8, p->ic,
                    p->trans);
        }
    }
    fprintf(f, "# calls\ncaller\tswi\tcalls\n");
    g_hash_table_iter_init(&it, edges);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        uint64_t *e = v;
        if (e[1]) {
            fprintf(f, "%05x\t%05x\t%" PRIu64 "\n", (uint32_t)(e[0] >> 32),
                    (uint32_t)e[0], e[1]);
        }
    }
    fclose(f);
    rename(tmp, name);
}

static void zero(void)
{
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, swis);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        Swi *s = v;
        int active = s->active;
        memset(s, 0, sizeof *s);
        s->swi = GPOINTER_TO_UINT(k) - 1;
        s->active = active;
    }
    g_hash_table_iter_init(&it, pages);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        ((Page *)v)->ic = ((Page *)v)->trans = 0;
    }
    g_hash_table_iter_init(&it, edges);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        ((uint64_t *)v)[1] = 0;
    }
    /* frames still open start again from here */
    for (int i = 0; i < depth; i++) {
        stack[i].ic0 = icount;
        stack[i].ns0 = now_ns();
        stack[i].child_ic = stack[i].child_ns = 0;
    }
    icount = tbcount = 0;
    start_ns = now_ns();
}

/* the SWI intercept has (or hasn't) seen the SWI at the top of the stack */
static void resolve_top(void)
{
    Frame *f = &stack[depth - 1];
    uint32_t n, r[6];
    if (qemu_plugin_riscos_swi(&n, r) == f->seq) {
        depth--;                        /* not a RISC OS SWI */
        return;
    }
    n &= 0xfdffff;                      /* X bit ignored */
    if (n == 0x42 && r[0] == MAGIC) {   /* OS_ReadMonotonicTime "PROF" */
        depth--;
        if (r[1] == 1) {
            zero();
        } else if (r[1] == 2) {
            dump(outname);
        } else if (r[1] == 3) {
            char name[4096];
            snprintf(name, sizeof name, "%s.%u", outname, r[2]);
            dump(name);
        }
        return;
    }
    if (n == 0x34) {                    /* OS_CallAVector: by vector (r9) */
        n = 0x1000000 | (r[4] & 0xff);
    } else if (n == 0x06 || n == 0x07 || n == 0x2e) {
        /* OS_Byte, OS_Word, OS_SpriteOp: by reason code (r0, low byte) */
        n = 0x2000000 | (n << 8) | (r[0] & 0xff);
    }
    Swi *s = swi_get(n);
    s->calls++;
    switch (n) {
    case 0x400c7:                       /* Wimp_Poll */
    case 0x400e1:                       /* Wimp_PollIdle */
    case 0x11:                          /* OS_Exit */
    case 0x50:                          /* OS_ExitAndDie */
        depth--;
        clear_stack();
        return;
    }
    if (s->active++) {
        s->nested++;
    }
    f->s = s;
    if (depth > 1 && stack[depth - 2].s) {  /* who called it */
        uint64_t k = (uint64_t)stack[depth - 2].s->swi << 32 | n;
        uint64_t *e = g_hash_table_lookup(edges, &k);
        if (!e) {
            e = g_new0(uint64_t, 2);
            e[0] = k;
            g_hash_table_insert(edges, e, e);
        }
        e[1]++;
    }
    f->sp = r[5];
}

static void end_frame(int i, uint64_t ns)
{
    while (depth > i + 1) {
        drop_frame(&stack[--depth]);
    }
    Frame *f = &stack[--depth];
    uint64_t ic = icount - f->ic0, t = ns - f->ns0;
    Swi *s = f->s;
    s->self_ic += ic - f->child_ic;
    s->self_ns += t - f->child_ns;
    s->active--;
    s->incl_ic += ic;                   /* recursion counts twice: see nested */
    s->incl_ns += t;
    if (depth) {
        stack[depth - 1].child_ic += ic;
        stack[depth - 1].child_ns += t;
    }
}

static void tb_exec(unsigned int vcpu, void *udata)
{
    uint32_t pc = (uint32_t)(uintptr_t)udata;
    g_mutex_lock(&lock);
    tbcount++;
    if (depth && !stack[depth - 1].s) {
        resolve_top();
    }
    uint32_t sp = 0;
    bool have_sp = false;
    for (int i = depth - 1; i >= 0; i--) {
        if (stack[i].ret == pc && stack[i].s) {
            if (!have_sp) {
                sp = qemu_plugin_riscos_sp();
                have_sp = true;
            }
            if (stack[i].sp == sp) {
                end_frame(i, now_ns());
                break;
            }
        }
    }
    if ((tbcount & 0xfffff) == 0) {
        uint64_t t = now_ns();
        if (t - last_dump_ns > 5000000000ull) {
            last_dump_ns = t;
            dump(outname);
        }
    }
    g_mutex_unlock(&lock);
}

static void swi_exec(unsigned int vcpu, void *udata)
{
    g_mutex_lock(&lock);
    if (depth && !stack[depth - 1].s) {
        resolve_top();                  /* an SWI straight after an SWI */
    }
    if (depth == DEPTH) {               /* drop the oldest */
        drop_frame(&stack[0]);
        memmove(stack, stack + 1, sizeof stack[0] * (DEPTH - 1));
        depth--;
    }
    Frame *f = &stack[depth++];
    f->ret = (uint32_t)(uintptr_t)udata + 4;
    f->seq = qemu_plugin_riscos_swi(NULL, NULL);
    f->s = NULL;
    f->ic0 = icount;
    f->ns0 = now_ns();
    f->child_ic = f->child_ns = 0;
    g_mutex_unlock(&lock);
}

static void tb_trans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    uint64_t pc = qemu_plugin_tb_vaddr(tb);
    size_t n = qemu_plugin_tb_n_insns(tb);
    uint32_t page = (uint32_t)pc >> 8;
    g_mutex_lock(&lock);
    Page *p = g_hash_table_lookup(pages, GUINT_TO_POINTER(page + 1));
    if (!p) {
        p = g_new0(Page, 1);
        p->page = page;
        g_hash_table_insert(pages, GUINT_TO_POINTER(page + 1), p);
    }
    p->trans++;
    g_mutex_unlock(&lock);
    qemu_plugin_register_vcpu_tb_exec_inline(tb, QEMU_PLUGIN_INLINE_ADD_U64,
                                             &icount, n);
    qemu_plugin_register_vcpu_tb_exec_inline(tb, QEMU_PLUGIN_INLINE_ADD_U64,
                                             &p->ic, n);
    qemu_plugin_register_vcpu_tb_exec_cb(tb, tb_exec, QEMU_PLUGIN_CB_NO_REGS,
                                         (void *)(uintptr_t)pc);
    for (size_t i = 0; i < n; i++) {
        struct qemu_plugin_insn *insn = qemu_plugin_tb_get_insn(tb, i);
        uint32_t w;
        if (qemu_plugin_insn_size(insn) != 4) {
            continue;                   /* Thumb: the intercept ignores it */
        }
        memcpy(&w, qemu_plugin_insn_data(insn), 4);
        if ((w & 0x0f000000) == 0x0f000000 && (w >> 28) != 0xf) {
            qemu_plugin_register_vcpu_insn_exec_cb(
                insn, swi_exec, QEMU_PLUGIN_CB_NO_REGS,
                (void *)(uintptr_t)qemu_plugin_insn_vaddr(insn));
        }
    }
}

static void at_exit(qemu_plugin_id_t id, void *p)
{
    g_mutex_lock(&lock);
    dump(outname);
    g_mutex_unlock(&lock);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,
                                           const qemu_info_t *info,
                                           int argc, char **argv)
{
    outname = g_strdup("swiprof.tsv");
    for (int i = 0; i < argc; i++) {
        if (g_str_has_prefix(argv[i], "out=")) {
            g_free(outname);
            outname = g_strdup(argv[i] + 4);
        }
    }
    swis = g_hash_table_new(NULL, NULL);
    pages = g_hash_table_new(NULL, NULL);
    edges = g_hash_table_new(g_int64_hash, g_int64_equal);
    start_ns = last_dump_ns = now_ns();
    qemu_plugin_register_vcpu_tb_trans_cb(id, tb_trans);
    qemu_plugin_register_atexit_cb(id, at_exit, NULL);
    return 0;
}
