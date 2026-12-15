/* A 32-bit thread arms a hardware write watchpoint through an exception
 * context, as The Bureau's start-up code does, then raises two ordinary
 * software exceptions (thread naming and an application code). PASS needs the
 * watchpoint to stay armed (read back and actually firing) after both raises.
 * Exit code 0 = PASS, 1 = FAIL, 2 = setup failure. */
#include <windows.h>
#include <stdio.h>

#define APP_EXCEPTION 0xE0B0DE01
#define NAME_EXCEPTION 0x406D1388

static volatile LONG watched;
static volatile LONG hits;
static volatile DWORD raise_seen_dr7[2];
static volatile LONG raise_index;

static LONG CALLBACK handler( EXCEPTION_POINTERS *ptrs )
{
    EXCEPTION_RECORD *rec = ptrs->ExceptionRecord;
    CONTEXT *ctx = ptrs->ContextRecord;

    switch (rec->ExceptionCode)
    {
    case EXCEPTION_BREAKPOINT:
        /* Arm Dr0 as a 4-byte write watchpoint on 'watched'. */
        ctx->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        ctx->Dr0 = (DWORD)&watched;
        ctx->Dr6 = 0;
        ctx->Dr7 = 0x1 | (0x1 << 16) | (0x3 << 18);
        ctx->Eip = (DWORD)rec->ExceptionAddress + 1;
        return EXCEPTION_CONTINUE_EXECUTION;
    case EXCEPTION_SINGLE_STEP:
        InterlockedIncrement( &hits );
        return EXCEPTION_CONTINUE_EXECUTION;
    case NAME_EXCEPTION:
    case APP_EXCEPTION:
        if (raise_index < 2) raise_seen_dr7[raise_index++] = ctx->Dr7;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static BOOL read_dr( DWORD *dr0, DWORD *dr7 )
{
    CONTEXT ctx = { 0 };

    ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    if (!GetThreadContext( GetCurrentThread(), &ctx )) return FALSE;
    *dr0 = ctx.Dr0;
    *dr7 = ctx.Dr7;
    return TRUE;
}

static BOOL check( const char *step, LONG expected_hits )
{
    DWORD dr0 = 0, dr7 = 0;
    BOOL armed, fired;

    InterlockedExchange( &watched, watched + 1 );
    armed = read_dr( &dr0, &dr7 ) && dr0 == (DWORD)&watched && (dr7 & 1);
    fired = hits == expected_hits;
    printf( "%s: Dr0=%08lx Dr7=%08lx hits=%ld (expected %ld) -> %s\n", step, dr0, dr7,
            hits, expected_hits, armed && fired ? "ok" : "LOST" );
    return armed && fired;
}

int main( void )
{
    struct { DWORD type; const char *name; DWORD thread; DWORD flags; } info = { 0x1000, "repro", (DWORD)-1, 0 };
    BOOL wow64 = FALSE, ok;

    IsWow64Process( GetCurrentProcess(), &wow64 );
    printf( "wow64 process: %d\n", wow64 );
    if (!AddVectoredExceptionHandler( 1, handler )) return 2;

    __asm__ volatile ( "int3" );
    if (!check( "armed", 1 ))
    {
        printf( "RESULT: SETUP-FAIL (watchpoint never armed)\n" );
        return 2;
    }

    RaiseException( NAME_EXCEPTION, 0, sizeof(info) / sizeof(ULONG_PTR), (ULONG_PTR *)&info );
    ok = check( "after thread-naming raise", 2 );
    RaiseException( APP_EXCEPTION, 0, 0, NULL );
    ok = check( "after application raise", 3 ) && ok;

    printf( "raise contexts reported Dr7=%08lx, %08lx\n", raise_seen_dr7[0], raise_seen_dr7[1] );
    printf( "RESULT: %s\n", ok ? "PASS" : "FAIL" );
    return ok ? 0 : 1;
}
