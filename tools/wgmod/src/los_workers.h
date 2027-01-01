/* A few threads for work that reads and writes only our own memory: never an object of the game, which they have no right
 * to touch. One piece of work at a time. It goes through phases, each cut into chunks that can run in any order; the thread
 * that finishes a phase's last chunk prepares the next one, so phases see everything the ones before them wrote.
 * Without threads (none could be made) the query thread does the chunks itself, as its time allows. */
#ifndef WGMOD_LOS_WORKERS_H
#define WGMOD_LOS_WORKERS_H

#define LOS_WORKERS_MAX 6
#define LOS_WORK_CHUNKS 0xFFFFu          /* more than any phase has: no chunk left to take */
typedef struct {
    /* Chunks of phase number, which the worker may use its own scratch for; 0 when it cannot go on. */
    int (*chunk)(u32 worker, u32 phase, u32 number);
    /* How many chunks phase has, after preparing it; 0 for none. */
    u32 (*phase)(u32 phase);
    u32 phases;
} los_work;
static struct {
    los_work work;
    HANDLE wake;
    u32 threads; int made;
    /* Shared: only through LOS_GET, LOS_SET and the __sync functions. */
    u32 at;                              /* the phase's serial number << 16 | the next chunk */
    u32 chunks, done, phase;
    u32 busy_us;                         /* time in chunks, all threads together */
    int running, cancelled, failed;
    long long began, ended;              /* of the last piece of work; ended is written before running is cleared */
} g_los_work;
/* What a thread wrote before LOS_SET, another sees after LOS_GET has given it that value. */
#define LOS_GET(what) __atomic_load_n(&g_los_work.what,__ATOMIC_ACQUIRE)
#define LOS_SET(what,v) __atomic_store_n(&g_los_work.what,(v),__ATOMIC_RELEASE)

/* Closes the phase just finished and opens the next that has anything to do. */
static void los_work_advance(void)
{
    u32 serial = LOS_GET(at) >> 16;
    /* Nobody may take a chunk while the numbers below change. */
    __atomic_store_n(&g_los_work.at,serial << 16 | LOS_WORK_CHUNKS,__ATOMIC_SEQ_CST);
    u32 chunks = 0, phase = LOS_GET(phase);
    while (!chunks && ++phase < g_los_work.work.phases && !LOS_GET(cancelled) && !LOS_GET(failed)) {
        volatile int prepared = 0;
        LOS_SET(phase,phase);
        WG_GUARD(WF_LOS) { LOS_SET(chunks,g_los_work.work.phase(phase)); prepared = 1; }
        if (!prepared) LOS_SET(failed,1);
        chunks = prepared ? LOS_GET(chunks) : 0;
        if (chunks >= LOS_WORK_CHUNKS) { LOS_SET(failed,1); chunks = 0; }
    }
    if (!chunks) { QueryPerformanceCounter(&g_los_work.ended); LOS_SET(running,0); return; }
    LOS_SET(done,0);
    LOS_SET(at,(serial+1) << 16);
    if (g_los_work.threads > 1) ReleaseSemaphore(g_los_work.wake,(int)g_los_work.threads-1,0);
}

/* Takes chunks until none are left, or until budget microseconds after start when budget is not 0. */
static void los_work_run(u32 worker, long long start, u32 budget)
{
    while (LOS_GET(running)) {
        /* In this order: a phase that changes in between changes at too, and the exchange below then fails. */
        u32 at = LOS_GET(at), chunk = at & 0xFFFF;
        u32 chunks = LOS_GET(chunks), phase = LOS_GET(phase);
        if (chunk >= chunks) return;
        if (!__sync_bool_compare_and_swap(&g_los_work.at,at,at+1)) continue;
        long long before, after;
        QueryPerformanceCounter(&before);
        if (!LOS_GET(cancelled) && !LOS_GET(failed)) {
            volatile int finished = 0;
            WG_GUARD(WF_LOS) { finished = g_los_work.work.chunk(worker,phase,chunk); }
            if (!finished) LOS_SET(failed,1);
        }
        QueryPerformanceCounter(&after);
        __sync_fetch_and_add(&g_los_work.busy_us,los_elapsed_us(before,after));
        if (__sync_add_and_fetch(&g_los_work.done,1) == chunks) los_work_advance();
        if (budget && los_elapsed_us(start,after) >= budget) return;
    }
}

static u32 WINAPI los_work_thread(void *number)
{
    for (;;) {
        if (WaitForSingleObject(g_los_work.wake,0xFFFFFFFFu)) return 0;
        los_work_run((u32)(unsigned long)number,0,0);
    }
}

/* Half of the processors less one, at least one. Below the game's own threads in priority: they come first. */
static void los_work_make_threads(void)
{
    if (g_los_work.made) return;
    g_los_work.made = 1;
    u32 system[9] = {0};
    GetSystemInfo(system);
    u32 want = system[5] >= 6 ? system[5]/2-1 : 1;       /* +14: number of processors */
    if (want > LOS_WORKERS_MAX) want = LOS_WORKERS_MAX;
    g_los_work.wake = CreateSemaphoreA(0,0,0x7FFFFFFF,0);
    if (g_los_work.wake) for (u32 i = 0; i < want; i++) {
        HANDLE thread = CreateThread(0,0x40000,los_work_thread,(void *)(unsigned long)g_los_work.threads,0x10000 /* that is its reserve */,0);
        if (!thread) break;
        SetThreadPriority(thread,-1 /* BELOW_NORMAL */);
        CloseHandle(thread);
        g_los_work.threads++;
    }
    sbuf b = SBUF(96);
    sb_s(&b,"dui: LOS mesh worked out from the mod's own copy of the map, worker threads: "); sb_u(&b,g_los_work.threads);
    sb_log(&b);
}

/* Only when nothing is running. */
static void los_work_start(los_work work)
{
    g_los_work.work = work;
    LOS_SET(cancelled,0); LOS_SET(failed,0);
    QueryPerformanceCounter(&g_los_work.began);
    LOS_SET(busy_us,0); LOS_SET(phase,0xFFFFFFFFu);
    LOS_SET(running,1);
    los_work_advance();
    /* advance counts its caller as one that goes on working; this thread does not. */
    if (LOS_GET(running) && g_los_work.threads) ReleaseSemaphore(g_los_work.wake,1,0);
}
#endif
