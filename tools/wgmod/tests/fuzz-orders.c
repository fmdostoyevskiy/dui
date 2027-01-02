/* Fault injection for the sim-reading code: the mock world of tests/orders.c, with random words of it overwritten by
 * junk (null, all ones, small numbers, wild addresses, pointers into the wrong object, huge counts, NaNs), then the
 * producers run on it: the orders producer (two rounds and a render) and the artillery correction chain.
 *
 * mapped_ptr / probe_copy here really test the memory (a pipe write answers EFAULT without a signal), so a fault is
 * a read that no check covered. In the game such a read is caught by the guard around the hook; this test lists
 * where they are. It fails on any of them, and on what a guard cannot make safe: a hang (a loop whose bound came
 * from junk) and a write to sim memory (the mod only reads it). A call through a junk code pointer is counted but
 * passes: fault_handler contains it (tests/crash-log.c).
 *
 * Usage: fuzz-orders [iterations [first seed]]. A failing seed replays with: fuzz-orders 1 SEED. */
#define _GNU_SOURCE
#define link mock_link   /* <signal.h> declares link(); the mock world has an array of that name */
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <ucontext.h>
#undef link
typedef unsigned int u32;
typedef unsigned char u8;
extern long write(int, const void *, unsigned long);
extern long read(int, void *, unsigned long);
extern int pipe(int *);
#define WG_FUZZ_PROBE
static int mapped_ptr(const void *p, u32 n);
static int probe_copy(void *dst, const void *src, u32 n);
static int probe_readable(const void *p, u32 n) { return mapped_ptr(p,n); }
static u8 *alliance_ptr;
#define AR_ALLIANCE ((u8 *const *)&alliance_ptr)
#define main orders_regression_main
#include "orders.c"
#undef main
extern long strtol(const char *, char **, int);

static int pipefd[2];
static int readable_bytes(const void *p, u32 n)
{
    const u8 *q = p;
    u8 sink[4096];
    while (n) {
        u32 c = n > sizeof sink ? (u32)sizeof sink : n;
        if (write(pipefd[1],q,c) != (long)c) return 0;
        for (u32 got = 0; got < c;) { long r = read(pipefd[0],sink,c-got); if (r <= 0) return 0; got += (u32)r; }
        q += c; n -= c;
    }
    return 1;
}
static int mapped_ptr(const void *p, u32 n) { return heap_ptr(p) && readable_bytes(p,n); }
static int probe_copy(void *dst, const void *src, u32 n)
{
    if (!heap_ptr(src) || !readable_bytes(src,n)) return 0;
    memcpy(dst,src,n);
    return 1;
}

/* The alliance table ar_relation reads: 20 teams, team 3 (ours) allied with itself, enemy of team 0. */
static u8 alliance[0x2C], alliance_rows[20*20];
static u32 alliance_cells[20][20];
static void put_alliance(void)
{
    alliance_ptr = alliance;
    *(u32 *)(alliance+0x24) = (u32)alliance_rows; *(u32 *)(alliance+0x28) = 20;
    for (u32 a = 0; a < 20; a++) {
        *(u32 *)(alliance_rows+a*20+0xC) = (u32)alliance_cells[a]; *(u32 *)(alliance_rows+a*20+0x10) = 20;
        for (u32 b = 0; b < 20; b++) alliance_cells[a][b] = a == b ? 1 : 2;
    }
}

/* Everything of the mock world a corruption may land in. */
#define R(x) {#x,(u8 *)&(x),sizeof(x)}
static u8 in_drive[0x2D0];
static const struct region { const char *name; u8 *p; u32 n; } regions[] = {
    R(keys),R(tables),R(world),R(player),R(other_player),R(tokens),R(object_data),R(objects),R(banks),R(units),
    R(spatial),R(visibility),R(state),R(groupable),R(group1),R(handler),R(link),R(company),R(move_params),R(attack_params),
    R(load_params),R(dest_params),R(waypoints),R(queue),R(cursor),R(selection),R(selected),R(span_data),R(ghost),R(production),R(purchase),
    R(in_movement),R(in_descriptor),R(in_parts),R(in_part),R(in_part_keys),R(in_graphs),R(in_finder),R(in_drive),
    R(collections),R(collection_vt),R(alliance),R(alliance_rows),R(alliance_cells),R(tokens_ptr),R(keys_ptr),R(world_ptr),R(multiplier)};
#define NREGIONS (sizeof regions/sizeof regions[0])
static u8 snapshot[sizeof(regions)/sizeof(regions[0])][0x600];

static unsigned long long rng_state;
static u32 rnd(void)
{
    rng_state ^= rng_state << 13; rng_state ^= rng_state >> 7; rng_state ^= rng_state << 17;
    return (u32)(rng_state >> 16);
}

static u32 junk(void)
{
    switch (rnd() % 10) {
    case 0: return 0;
    case 1: return 0xFFFFFFFFu;
    case 2: return rnd() % 256;
    case 3: return rnd() | 0x80000000u;                    /* kernel half */
    case 4: return rnd();                                  /* wild */
    case 5: case 6: { const struct region *r = &regions[rnd() % NREGIONS]; return (u32)(unsigned long)(r->p + rnd() % r->n); }
    case 7: return 0x10000000u | rnd();                    /* a huge count */
    case 8: return 0x7FC00000u;                            /* NaN as a float */
    default: return rnd() & 0xFFFF;
    }
}

/* What went wrong in one iteration. */
enum { OK, FAULT_READ, FAULT_WRITE, HANG };
static sigjmp_buf outcome_jump;
static volatile int outcome;
static volatile unsigned long fault_rip, fault_addr, fault_caller;
static void on_signal(int sig, siginfo_t *info, void *uc_)
{
    ucontext_t *uc = uc_;
    if (sig == SIGALRM) outcome = HANG;
    else {
        outcome = (uc->uc_mcontext.gregs[REG_ERR] & 2) ? FAULT_WRITE : FAULT_READ;
        fault_rip = (unsigned long)uc->uc_mcontext.gregs[REG_RIP];
        fault_addr = (unsigned long)info->si_addr;
        fault_caller = *(unsigned long *)uc->uc_mcontext.gregs[REG_RSP];   /* the return address, if it was a call */
    }
    siglongjmp(outcome_jump,1);
}

static void reset_world(void)
{
    for (u32 i = 0; i < NREGIONS; i++) memset(regions[i].p,0,regions[i].n);
    multiplier = 26; banks = 2; keys_ptr = keys; world_ptr = world;   /* initialised statics of tests/orders.c */
    setup();
    put_alliance(); put_ghost();
    /* The enemy's unit stands in for the stack a purchase brings: it has what the path finder is asked about. */
    put_vehicle(1,0); *(u32 *)(company[1]+0x10) = STACK; *(u32 *)(units[1]+0x28) = (u32)in_descriptor;
    put_module(K_HANDLER,ENEMY,in_drive,OD_VT_LAND_HANDLER); *(u32 *)(in_drive+4) = (u32)in_movement; in_forget();
    *(u32 *)(units[0]+0x24) = TEAM_ID; *(u32 *)(units[1]+0x24) = OTHER_TEAM_ID;   /* owner object, read by ar_corrected */
    batch_vt[0] = (u32)mock_allocate; batch_vt[2] = (u32)mock_commit; batch[0] = (u32)batch_vt;
}

#define MAX_SITES 64
static struct { unsigned long rip; u32 hits, seed, offset, value; const char *region; unsigned long addr; } sites[MAX_SITES];
static u32 site_count;
static unsigned long call_sites[8]; static u32 call_hits[8], call_site_count;
static u32 drawn, bad_calls, hangs, writes, writes_example_seed, hang_seed, runs_ok, runs_faulted;

/* Whether a collection's virtual slot now holds some other address inside the image range. A junk call usually faults
 * at its target; this test binary lies in that range too, so one can also land in the middle of real code and fault
 * there, which says nothing about the mod's own reads. */
static int junk_method(void)
{
    for (u32 i = 0; i < sizeof tables/sizeof *tables; i++) {
        u32 vt, fn;
        if (tables[i] && probe_copy(&vt,(const void *)(unsigned long)tables[i],4) && code_ptr(vt) &&
            probe_copy(&fn,(const u8 *)(unsigned long)vt+0x40,4) && code_ptr(fn) && fn != (u32)(unsigned long)spans) return 1;
    }
    return 0;
}

static int fuzz_main(int argc, char **argv)
{
    u32 iterations = argc > 1 ? (u32)strtol(argv[1],0,10) : 4000, first = argc > 2 ? (u32)strtol(argv[2],0,10) : 1;
    if (pipe(pipefd)) return 2;
    struct sigaction sa;
    memset(&sa,0,sizeof sa);
    sa.sa_sigaction = on_signal; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV,&sa,0); sigaction(SIGBUS,&sa,0); sigaction(SIGALRM,&sa,0);

    /* The baseline must really exercise the producers, or a clean run proves nothing. */
    reset_world();
    for (u32 i = 0; i < 8; i++) refresh();
    render();
    ar_correction base = ar_corrected(ENEMY,3);
    if (published()->h.strips != 6 || !quads_submitted || base.relation != 2 || base.sight != 2 || base.corrected != 1) {
        printf("fuzz orders: the uncorrupted world does not exercise the code (strips %u, quads %u, relation %u, sight %u)\n",
               published()->h.strips,quads_submitted,base.relation,base.sight);
        return 1;
    }
    for (u32 it = 0; it < iterations; it++) {
        u32 seed = first+it;
        rng_state = 0x9E3779B97F4A7C15ull ^ ((unsigned long long)seed * 0xD1B54A32D192ED03ull);
        for (u32 i = 0; i < 4; i++) rnd();
        reset_world();
        g_orders_always = seed & 1;
        u32 hit_region = 0, hit_offset = 0, hit_value = 0;
        u32 words = 1 + rnd() % 3;
        for (u32 w = 0; w < words; w++) {
            hit_region = rnd() % NREGIONS;
            const struct region *r = &regions[hit_region];
            hit_offset = rnd() % (r->n/4) * 4;
            hit_value = junk();
            if (r->n >= 4) *(u32 *)(r->p+hit_offset) = hit_value;
        }
        for (u32 i = 0; i < NREGIONS; i++) memcpy(snapshot[i],regions[i].p,regions[i].n < 0x600 ? regions[i].n : 0x600);
        outcome = OK;
        struct itimerval t = {{0,0},{1,0}};
        if (!sigsetjmp(outcome_jump,1)) {
            setitimer(ITIMER_REAL,&t,0);
            for (u32 i = 0; i < 8; i++) refresh();
            render();
            volatile u32 sink = 0;
            ar_correction c = ar_corrected(ENEMY,3); sink += c.relation;
            c = ar_corrected(OWN,3); sink += c.relation;
            c = ar_corrected(OWN,OTHER_TEAM_ID); sink += c.relation;
            (void)sink;
        }
        struct itimerval off = {{0,0},{0,0}};
        setitimer(ITIMER_REAL,&off,0);
        /* The mod only reads the sim: anything that changed in the world was written by it. */
        for (u32 i = 0; i < NREGIONS && outcome == OK; i++) {
            u32 n = regions[i].n < 0x600 ? regions[i].n : 0x600;
            for (u32 k = 0; k < n; k++)
                if (regions[i].p[k] != snapshot[i][k]) { outcome = FAULT_WRITE; fault_rip = 0; fault_addr = (unsigned long)(regions[i].p+k); break; }
        }
        if (outcome == OK) { runs_ok++; if (published()->h.strips >= 4) drawn++; continue; }
        runs_faulted++;
        if (outcome == HANG) { if (!hangs++) hang_seed = seed; continue; }
        if (outcome == FAULT_WRITE) { if (!writes++) writes_example_seed = seed; continue; }
        if (fault_addr != fault_rip && junk_method()) { bad_calls++; continue; }
        if (fault_addr == fault_rip) {
            bad_calls++;
            u32 c = 0;
            while (c < call_site_count && call_sites[c] != fault_caller) c++;
            if (c == call_site_count && c < 8) call_sites[call_site_count++] = fault_caller;
            if (c < 8) call_hits[c]++;
            continue;
        }   /* a call through a junk code pointer: fault_handler contains it */
        u32 s = 0;
        while (s < site_count && sites[s].rip != fault_rip) s++;
        if (s == site_count) {
            if (site_count == MAX_SITES) continue;
            sites[site_count++] = (typeof(sites[0])){fault_rip,0,seed,hit_offset,hit_value,regions[hit_region].name,fault_addr};
        }
        sites[s].hits++;
    }

    printf("fuzz orders: %u runs, %u clean (%u still drawing the orders), %u faulted\n"
           "  %u calls through a junk code pointer (contained by fault_handler), %u unchecked-read sites, %u hangs, %u writes to the sim\n",
           iterations,runs_ok,drawn,runs_faulted,bad_calls,site_count,hangs,writes);
    for (u32 s = 0; s < site_count; s++)
        printf("  unchecked read at %#lx x%u: first seed %u (%s+%#x := %#x, touched %#lx)\n",sites[s].rip,sites[s].hits,
               sites[s].seed,sites[s].region,sites[s].offset,sites[s].value,sites[s].addr);
    for (u32 c = 0; c < call_site_count; c++) printf("  junk call from %#lx x%u\n",call_sites[c],call_hits[c]);
    if (hangs) printf("  HANG: seed %u\n",hang_seed);
    if (writes) printf("  WRITE to sim memory: seed %u\n",writes_example_seed);
    return (hangs || writes || site_count) ? 1 : 0;
}

static int fuzz_argc; static char **fuzz_argv; static int fuzz_result;
static void on_fuzz_stack(void) { fuzz_result = fuzz_main(fuzz_argc,fuzz_argv); }
int main(int argc, char **argv)
{
    void *stack = mmap(0,1024*1024,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);
    if (stack == MAP_FAILED || (unsigned long)stack+1024*1024 > 0x100000000UL) return 2;
    fuzz_argc = argc; fuzz_argv = argv;
    getcontext(&test_context);
    test_context.uc_stack.ss_sp = stack; test_context.uc_stack.ss_size = 1024*1024;
    test_context.uc_link = &host_context;
    makecontext(&test_context,on_fuzz_stack,0);
    swapcontext(&host_context,&test_context);
    munmap(stack,1024*1024);
    return fuzz_result;
}
