/* Checks that 32-bit code keeps its hardware breakpoints across exceptions it
 * raises, and that explicit debug register input to NtRaiseException still
 * applies.
 *
 * A worker thread runs each case on its own. It arms Dr0 as a 4-byte write
 * watch on watch_a (int3 to a vectored handler, as The Bureau does, or
 * SetThreadContext), and checks the arming: the main thread suspends the
 * worker and reads its debug registers, and a write to watch_a must trap
 * with DR6.B0. Then it runs the case's action and checks the result the same
 * way: the context delivered to the handler, the suspended-thread read, and
 * whether writes to watch_a and watch_b trap. Finally it disarms and checks
 * that neither address traps any more.
 *
 * The expected results are those of Windows. A debugger-attached case is not
 * covered.
 *
 * Exit code 0 = PASS, 1 = FAIL, 2 = setup failure. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define CASE_EXCEPTION 0xE0B0DE01
#define NAME_EXCEPTION 0x406D1388
#define WX86_SINGLE_STEP 0x4000001E
#define WX86_BREAKPOINT 0x4000001F
#define UNWINDING_FLAGS 0x6 /* EXCEPTION_UNWINDING | EXCEPTION_EXIT_UNWIND */
#define WATCH_DR7 (0x1 | (0x1 << 16) | (0x3 << 18)) /* L0, write, 4 bytes */
#define POISON_DR7 0x55
#define POISON_DR6 0xdeadbee0

typedef NTSTATUS (NTAPI *raise_fn)( EXCEPTION_RECORD *, CONTEXT *, BOOLEAN );

enum outcome { KEEP_A, REPLACE_B, CLEARED };
enum arming { ARM_INT3, ARM_SET_CONTEXT };
enum direct_kind { DIRECT_REPLACE, DIRECT_CLEAR, DIRECT_NO_FLAG, DIRECT_RO_REPLACE, DIRECT_RO_NO_FLAG };

struct dr_state { BOOL ok; DWORD dr0, dr7; };
struct traps { LONG b0, other; };

static volatile LONG watch_a __attribute__((aligned(64)));
static volatile LONG watch_b __attribute__((aligned(64)));

static volatile LONG arm_a;
static volatile LONG b0_traps, other_traps;
static struct { LONG seen; DWORD flags, dr0, dr6, dr7; } delivered;

static HANDLE request_event, done_event, worker;
static struct dr_state observed;
static raise_fn pNtRaiseException;
static CONTEXT *ro_page;
static int setup_failed;
static const char * volatile stage = "start";

static void record_delivered( const CONTEXT *ctx )
{
    delivered.seen++;
    delivered.flags = ctx->ContextFlags;
    delivered.dr0 = ctx->Dr0;
    delivered.dr6 = ctx->Dr6;
    delivered.dr7 = ctx->Dr7;
}

static LONG CALLBACK vectored_handler( EXCEPTION_POINTERS *ptrs )
{
    EXCEPTION_RECORD *rec = ptrs->ExceptionRecord;
    CONTEXT *ctx = ptrs->ContextRecord;

    switch (rec->ExceptionCode)
    {
    case EXCEPTION_BREAKPOINT:
    case WX86_BREAKPOINT:
        ctx->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        ctx->Dr0 = arm_a ? (DWORD)&watch_a : 0;
        ctx->Dr1 = ctx->Dr2 = ctx->Dr3 = 0;
        ctx->Dr6 = 0;
        ctx->Dr7 = arm_a ? WATCH_DR7 : 0;
        ctx->Eip = (DWORD)rec->ExceptionAddress + 1;
        return EXCEPTION_CONTINUE_EXECUTION;
    case EXCEPTION_SINGLE_STEP:
    case WX86_SINGLE_STEP:
        if ((ctx->Dr6 & 0xf) == 1) b0_traps++;
        else other_traps++;
        ctx->Dr6 = 0;
        return EXCEPTION_CONTINUE_EXECUTION;
    case CASE_EXCEPTION:
        record_delivered( ctx );
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG CALLBACK unhandled_filter( EXCEPTION_POINTERS *ptrs )
{
    EXCEPTION_RECORD *rec = ptrs->ExceptionRecord;

    printf( "UNHANDLED %08lx at %p (stage %s, image %p) params %08lx %08lx, Eip=%08lx Esp=%08lx\n",
            rec->ExceptionCode, rec->ExceptionAddress, stage, GetModuleHandleA( NULL ),
            rec->NumberParameters > 0 ? (DWORD)rec->ExceptionInformation[0] : 0,
            rec->NumberParameters > 1 ? (DWORD)rec->ExceptionInformation[1] : 0,
            ptrs->ContextRecord->Eip, ptrs->ContextRecord->Esp );
    printf( "RESULT: SETUP-FAIL\n" );
    ExitProcess( 2 );
}

/* The main thread reads the worker's debug registers while it is suspended. */
static struct dr_state observe(void)
{
    SetEvent( request_event );
    WaitForSingleObject( done_event, INFINITE );
    return observed;
}

static void observer_loop(void)
{
    HANDLE handles[2] = { request_event, worker };
    CONTEXT ctx;

    while (WaitForMultipleObjects( 2, handles, FALSE, INFINITE ) == WAIT_OBJECT_0)
    {
        memset( &ctx, 0, sizeof(ctx) );
        ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        observed.ok = SuspendThread( worker ) != (DWORD)-1;
        observed.ok = GetThreadContext( worker, &ctx ) && observed.ok;
        ResumeThread( worker );
        observed.dr0 = ctx.Dr0;
        observed.dr7 = ctx.Dr7;
        SetEvent( done_event );
    }
}

static struct traps write_and_count( volatile LONG *target )
{
    struct traps t;

    b0_traps = other_traps = 0;
    *target = *target + 1;
    t.b0 = b0_traps;
    t.other = other_traps;
    return t;
}

static void arm_with_int3( LONG armed )
{
    arm_a = armed;
    __asm__ volatile ( "int3" ::: "memory" );
}

static BOOL arm_with_set_context(void)
{
    CONTEXT ctx;

    memset( &ctx, 0, sizeof(ctx) );
    ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    ctx.Dr0 = (DWORD)&watch_a;
    ctx.Dr7 = WATCH_DR7;
    return SetThreadContext( GetCurrentThread(), &ctx );
}

static void act_app_raise( int unused )
{
    RaiseException( CASE_EXCEPTION, 0, 0, NULL );
}

/* A thread-naming raise caught by an SEH filter that unwinds and jumps to
 * its handler block, as MSVC's __try/__except does. */
struct seh_frame { struct seh_frame *prev; void *handler; };
static void *naming_jump[5];

static EXCEPTION_DISPOSITION __cdecl naming_handler( EXCEPTION_RECORD *rec, void *frame,
                                                     CONTEXT *ctx, void *dispatch )
{
    if ((rec->ExceptionFlags & UNWINDING_FLAGS) || rec->ExceptionCode != NAME_EXCEPTION)
        return ExceptionContinueSearch;
    record_delivered( ctx );
    RtlUnwind( frame, NULL, rec, NULL );
    __builtin_longjmp( naming_jump, 1 );
}

static void __attribute__((noinline)) act_naming_raise( int unused )
{
    struct { DWORD type; const char *name; DWORD thread; DWORD flags; } info = { 0x1000, "repro", (DWORD)-1, 0 };
    struct seh_frame frame;

    __asm__ volatile ( "movl %%fs:0,%0" : "=r" (frame.prev) );
    frame.handler = (void *)naming_handler;
    if (!__builtin_setjmp( naming_jump ))
    {
        __asm__ volatile ( "movl %0,%%fs:0" :: "r" (&frame) : "memory" );
        RaiseException( NAME_EXCEPTION, 0, sizeof(info) / sizeof(ULONG_PTR), (ULONG_PTR *)&info );
        printf( "  thread-naming raise returned without the SEH handler\n" );
    }
    __asm__ volatile ( "movl %0,%%fs:0" :: "r" (frame.prev) : "memory" );
}

/* NtRaiseException with a caller-built context. It continues in
 * direct_resume on a scratch stack, so the dispatcher never writes over live
 * frames, and jumps back to the setjmp point. */
static CONTEXT raise_context;
static EXCEPTION_RECORD direct_record;
static void *direct_jump[5];
static DWORD resume_stack[4096] __attribute__((aligned(16)));

static void direct_resume(void)
{
    stage = "direct resume";
    __builtin_longjmp( direct_jump, 1 );
}

static void __attribute__((noinline)) act_direct_raise( int kind )
{
    static volatile LONG read_only;
    WORD cs, ss, ds, es, fs, gs;
    CONTEXT *ctx;
    DWORD old, flags;
    NTSTATUS status;

    read_only = kind == DIRECT_RO_REPLACE || kind == DIRECT_RO_NO_FLAG;
    stage = "direct setjmp";
    if (__builtin_setjmp( direct_jump ))
    {
        stage = "direct back";
        if (read_only) VirtualProtect( ro_page, 4096, PAGE_READWRITE, &old );
        return;
    }

    __asm__ volatile ( "movw %%cs,%0\n\tmovw %%ss,%1\n\tmovw %%ds,%2\n\tmovw %%es,%3\n\tmovw %%fs,%4\n\tmovw %%gs,%5"
                       : "=m" (cs), "=m" (ss), "=m" (ds), "=m" (es), "=m" (fs), "=m" (gs) );
    __asm__ volatile ( "pushfl\n\tpopl %0" : "=r" (flags) );
    ctx = read_only ? ro_page : &raise_context;
    memset( ctx, 0, sizeof(*ctx) );
    ctx->ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER | CONTEXT_SEGMENTS;
    ctx->SegCs = cs;
    ctx->SegSs = ss;
    ctx->SegDs = ds;
    ctx->SegEs = es;
    ctx->SegFs = fs;
    ctx->SegGs = gs;
    ctx->EFlags = flags;
    ctx->Eip = (DWORD)direct_resume;
    ctx->Esp = (DWORD)(resume_stack + 4096) - 16;
    switch (kind)
    {
    case DIRECT_REPLACE:
    case DIRECT_RO_REPLACE:
        ctx->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        ctx->Dr0 = (DWORD)&watch_b;
        ctx->Dr7 = WATCH_DR7;
        break;
    case DIRECT_CLEAR:
        ctx->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        break;
    case DIRECT_NO_FLAG:
    case DIRECT_RO_NO_FLAG:
        ctx->Dr0 = ctx->Dr1 = ctx->Dr2 = ctx->Dr3 = (DWORD)&watch_b;
        ctx->Dr6 = POISON_DR6;
        ctx->Dr7 = POISON_DR7;
        break;
    }
    if (read_only) VirtualProtect( ro_page, 4096, PAGE_READONLY, &old );

    memset( &direct_record, 0, sizeof(direct_record) );
    direct_record.ExceptionCode = CASE_EXCEPTION;
    direct_record.ExceptionAddress = (void *)ctx->Eip;
    stage = "direct raising";
    status = pNtRaiseException( &direct_record, ctx, TRUE );
    printf( "  NtRaiseException returned %08lx\n", status );
    if (read_only) VirtualProtect( ro_page, 4096, PAGE_READWRITE, &old );
}

struct test_case
{
    const char *name;
    enum arming arming;
    void (*action)( int );
    int arg;
    enum outcome expect;
};

static const struct test_case cases[] =
{
    { "app raise", ARM_INT3, act_app_raise, 0, KEEP_A },
    { "app raise after SetThreadContext arming", ARM_SET_CONTEXT, act_app_raise, 0, KEEP_A },
    { "thread naming, SEH filter and unwind", ARM_INT3, act_naming_raise, 0, KEEP_A },
    { "NtRaiseException replacing Dr0", ARM_INT3, act_direct_raise, DIRECT_REPLACE, REPLACE_B },
    { "NtRaiseException clearing", ARM_INT3, act_direct_raise, DIRECT_CLEAR, CLEARED },
    { "NtRaiseException without debug flag, poisoned", ARM_INT3, act_direct_raise, DIRECT_NO_FLAG, KEEP_A },
    { "NtRaiseException read-only, replacing Dr0", ARM_INT3, act_direct_raise, DIRECT_RO_REPLACE, REPLACE_B },
    { "NtRaiseException read-only, without debug flag", ARM_INT3, act_direct_raise, DIRECT_RO_NO_FLAG, KEEP_A },
};

static BOOL state_matches( enum outcome expect, DWORD dr0, DWORD dr7 )
{
    switch (expect)
    {
    case KEEP_A: return dr0 == (DWORD)&watch_a && (dr7 & 0xff) == 1;
    case REPLACE_B: return dr0 == (DWORD)&watch_b && (dr7 & 0xff) == 1;
    case CLEARED: return (dr7 & 0xff) == 0;
    }
    return FALSE;
}

static BOOL traps_match( enum outcome expect, struct traps a, struct traps b )
{
    if (a.other || b.other) return FALSE;
    return a.b0 == (expect == KEEP_A) && b.b0 == (expect == REPLACE_B);
}

/* Returns 1 on PASS, 0 on FAIL, -1 on setup failure. */
static int run_case( const struct test_case *c )
{
    struct dr_state before, after, disarmed;
    struct traps arm_trap, a, b, da, db;
    BOOL delivered_ok, state_ok, trap_ok;
    const char *delivered_note;

    printf( "CASE %s\n", c->name );
    if (c->arming == ARM_SET_CONTEXT)
    {
        if (!arm_with_set_context()) printf( "  SetThreadContext failed: %lu\n", GetLastError() );
    }
    else arm_with_int3( TRUE );
    before = observe();
    arm_trap = write_and_count( &watch_a );
    printf( "  armed: read %s Dr0=%08lx Dr7=%08lx, watch_a traps b0=%ld other=%ld\n",
            before.ok ? "ok" : "FAILED", before.dr0, before.dr7, arm_trap.b0, arm_trap.other );
    if (!before.ok || !state_matches( KEEP_A, before.dr0, before.dr7 ) || arm_trap.b0 != 1 || arm_trap.other)
    {
        printf( "  SETUP-FAIL: arming not verified\n" );
        return -1;
    }

    memset( &delivered, 0, sizeof(delivered) );
    c->action( c->arg );
    after = observe();
    a = write_and_count( &watch_a );
    b = write_and_count( &watch_b );

    if (delivered.seen != 1)
    {
        delivered_ok = FALSE;
        delivered_note = "not seen once";
    }
    else if (!(delivered.flags & CONTEXT_DEBUG_REGISTERS & ~CONTEXT_i386))
    {
        delivered_ok = TRUE;
        delivered_note = "no debug group";
    }
    else
    {
        delivered_ok = state_matches( c->expect, delivered.dr0, delivered.dr7 );
        delivered_note = delivered_ok ? "matches" : "WRONG";
    }
    state_ok = after.ok && state_matches( c->expect, after.dr0, after.dr7 );
    trap_ok = traps_match( c->expect, a, b );
    printf( "  delivered: flags=%08lx Dr0=%08lx Dr6=%08lx Dr7=%08lx (%s)\n",
            delivered.flags, delivered.dr0, delivered.dr6, delivered.dr7, delivered_note );
    printf( "  after: read %s Dr0=%08lx Dr7=%08lx (%s), traps watch_a b0=%ld other=%ld, watch_b b0=%ld other=%ld (%s)\n",
            after.ok ? "ok" : "FAILED", after.dr0, after.dr7, state_ok ? "matches" : "WRONG",
            a.b0, a.other, b.b0, b.other, trap_ok ? "matches" : "WRONG" );

    arm_with_int3( FALSE );
    disarmed = observe();
    da = write_and_count( &watch_a );
    db = write_and_count( &watch_b );
    if (!disarmed.ok || (disarmed.dr7 & 0xff) || da.b0 || da.other || db.b0 || db.other)
    {
        printf( "  SETUP-FAIL: disarming not verified (Dr7=%08lx)\n", disarmed.dr7 );
        return -1;
    }

    printf( "  -> %s\n", delivered_ok && state_ok && trap_ok ? "ok" : "FAIL" );
    return delivered_ok && state_ok && trap_ok;
}

static DWORD WINAPI worker_main( void *arg )
{
    int *failures = arg;
    unsigned int i;
    int r;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        r = run_case( &cases[i] );
        if (r < 0)
        {
            setup_failed = 1;
            break;
        }
        if (!r) (*failures)++;
    }
    return 0;
}

int main( void )
{
    const char *(CDECL *wine_get_version)(void);
    HMODULE ntdll = GetModuleHandleA( "ntdll.dll" );
    BOOL wow64 = FALSE;
    int failures = 0;

    setvbuf( stdout, NULL, _IONBF, 0 );
    SetUnhandledExceptionFilter( unhandled_filter );
    IsWow64Process( GetCurrentProcess(), &wow64 );
    wine_get_version = (void *)GetProcAddress( ntdll, "wine_get_version" );
    printf( "wow64 process: %d, wine: %s\n", wow64, wine_get_version ? wine_get_version() : "no" );
    printf( "debugger case: not covered\n" );

    pNtRaiseException = (raise_fn)GetProcAddress( ntdll, "NtRaiseException" );
    ro_page = VirtualAlloc( NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE );
    request_event = CreateEventA( NULL, FALSE, FALSE, NULL );
    done_event = CreateEventA( NULL, FALSE, FALSE, NULL );
    if (!pNtRaiseException || !ro_page || !request_event || !done_event
            || !AddVectoredExceptionHandler( 1, vectored_handler ))
    {
        printf( "RESULT: SETUP-FAIL\n" );
        return 2;
    }
    worker = CreateThread( NULL, 0, worker_main, &failures, 0, NULL );
    if (!worker)
    {
        printf( "RESULT: SETUP-FAIL\n" );
        return 2;
    }
    observer_loop();
    WaitForSingleObject( worker, INFINITE );

    if (setup_failed)
    {
        printf( "RESULT: SETUP-FAIL\n" );
        return 2;
    }
    printf( "RESULT: %s (%d of %u cases failed)\n", failures ? "FAIL" : "PASS", failures,
            (unsigned int)(sizeof(cases) / sizeof(cases[0])) );
    return failures ? 1 : 0;
}
