/* Save states: the whole game, written to a file and put back later.
 *
 * Only from the one place in the main loop that vexx_hooks.c calls from: the
 * host's call stack is the same there every time, so it needs no saving, and
 * the title runs in a single thread. vexx_freeze stops everything else that
 * touches guest memory (GPU, sound, controller, interrupts) first. */

#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <compressapi.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "vexx_state.h"

typedef void (*StateIo)(void *p, size_t n);
typedef struct { uint32_t guest_va; HANDLE host; uint32_t in_use; } KernelEvent;

extern int  xbox_OhciHold(int on);
extern int  xbox_Nv2aHold(int on);
extern int  xbox_DispatchGateTryEnter(void);
extern void xbox_DispatchGateLeave(void);
extern void mcpx_apu_hold(int on);
extern uint64_t xbox_ReadTimeStampCounter(void);
extern uint64_t g_xbox_tsc_shift;
extern uint32_t g_xbox_tick_shift;
extern __thread uint32_t g_esp;

extern void xbox_RegisterStateWalk(StateIo io);
extern void xbox_MemoryStateWalk(StateIo io);
extern void xbox_KernelStateWalk(StateIo io);
extern void nv2a_pb_exec_state_walk(StateIo io);
extern void xbox_OhciStateWalk(StateIo io);
extern void mcpx_apu_state_walk(StateIo io);
extern int  xbox_KernelStateBusy(void);
extern void xbox_KernelStateHandles(HANDLE **table, int *table_n, KernelEvent **events,
                                    int *events_n, uint32_t **events_top);

static uint64_t s_tsc;      /* the title's clocks when it was stopped */
static uint32_t s_tick;

int vexx_freeze(void)
{
    if (!xbox_OhciHold(1) || !xbox_Nv2aHold(1)) {
        xbox_Nv2aHold(0);
        xbox_OhciHold(0);
        return 0;
    }
    while (!xbox_DispatchGateTryEnter())
        Sleep(0);
    mcpx_apu_hold(1);
    s_tsc = xbox_ReadTimeStampCounter();
    s_tick = GetTickCount() + g_xbox_tick_shift;
    return 1;
}

void vexx_thaw(void)
{
    g_xbox_tsc_shift += s_tsc - xbox_ReadTimeStampCounter();
    g_xbox_tick_shift = s_tick - GetTickCount();
    mcpx_apu_hold(0);
    xbox_DispatchGateLeave();
    xbox_Nv2aHold(0);
    xbox_OhciHold(0);
}

/* ---- Host handles -------------------------------------------------------- */

enum { H_NONE, H_FILE, H_EVENT, H_SEMAPHORE, H_OTHER };
typedef struct {
    uint32_t table;                 /* 1: the handle table, 0: the event table */
    uint32_t index, guest_va, in_use;
    uint32_t kind;
    int32_t  a, b;                  /* event: type, state; semaphore: count, limit */
    uint32_t access;
    int64_t  pos;
    wchar_t  path[260];             /* file: relative to the working directory */
} HandleRec;

typedef LONG (NTAPI *NtQueryFn)(HANDLE, int, void *, ULONG, ULONG *);

static NtQueryFn nt(const char *name)
{
    return (NtQueryFn)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), name);
}

static void describe(HANDLE h, HandleRec *r)
{
    union { struct { USHORT len, max; wchar_t *s; } name; uint32_t w[14]; uint8_t raw[1024]; } info;

    r->kind = H_NONE;
    if (!h)
        return;
    r->kind = H_OTHER;
    if (nt("NtQueryObject")(h, 2, &info, sizeof info, NULL) < 0 || !info.name.s)
        return;
    if (!wcsncmp(info.name.s, L"Event", 5)) {
        int32_t e[2];
        if (nt("NtQueryEvent")(h, 0, e, sizeof e, NULL) >= 0) {
            r->kind = H_EVENT;
            r->a = e[0];
            r->b = e[1];
        }
    } else if (!wcsncmp(info.name.s, L"Semaphore", 9)) {
        int32_t s[2];
        if (nt("NtQuerySemaphore")(h, 0, s, sizeof s, NULL) >= 0) {
            r->kind = H_SEMAPHORE;
            r->a = s[0];
            r->b = s[1];
        }
    } else if (!wcsncmp(info.name.s, L"File", 4)) {
        wchar_t full[1024], cwd[1024];
        LARGE_INTEGER zero = { 0 }, pos = { 0 };
        DWORD n = GetFinalPathNameByHandleW(h, full, 1024, 0), c = 0;
        HANDLE d = CreateFileW(L".", 0, 7, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (d != INVALID_HANDLE_VALUE) {
            c = GetFinalPathNameByHandleW(d, cwd, 1024, 0);
            CloseHandle(d);
        }
        if (!n || n >= 1024 || !c || c >= 1024 || wcsncmp(full, cwd, c) || full[c] != L'\\'
            || n - c - 1 >= 260)
            return;                 /* not one of ours: cannot be kept */
        wcscpy(r->path, full + c + 1);
        SetFilePointerEx(h, zero, &pos, FILE_CURRENT);
        r->pos = pos.QuadPart;
        if (nt("NtQueryObject")(h, 0, &info, 56, NULL) >= 0)
            r->access = info.w[1];
        r->kind = H_FILE;
    }
}

/* Every host handle the title can name. Returns how many; fills at most max. */
static uint32_t list_handles(HandleRec *out, uint32_t max)
{
    HANDLE *table; KernelEvent *ev; uint32_t *top, n = 0;
    int table_n, ev_n, i;

    xbox_KernelStateHandles(&table, &table_n, &ev, &ev_n, &top);
    for (i = 0; i < table_n + (int)*top; i++) {
        int in_table = i < table_n, k = in_table ? i : i - table_n;
        HANDLE h = in_table ? table[k] : ev[k].in_use ? ev[k].host : NULL;
        if (!h)
            continue;
        if (n < max) {
            HandleRec *r = &out[n];
            memset(r, 0, sizeof *r);
            r->table = (uint32_t)in_table;
            r->index = (uint32_t)k;
            if (!in_table) {
                r->guest_va = ev[k].guest_va;
                r->in_use = ev[k].in_use;
            }
            describe(h, r);
        }
        n++;
    }
    return n;
}

static HANDLE open_file(const HandleRec *r)
{
    return CreateFileW(r->path, r->access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

/* Make the host handle in *slot what the record says. A thread or anything
 * else that cannot be made anew keeps the handle this run has there. */
static void restore_handle(HANDLE *slot, const HandleRec *r)
{
    HandleRec now;
    LARGE_INTEGER pos;

    memset(&now, 0, sizeof now);
    describe(*slot, &now);
    if (r->kind == H_OTHER && now.kind == H_OTHER)
        return;
    if (now.kind != r->kind || now.access != r->access || wcscmp(now.path, r->path)
        || (r->kind == H_EVENT && now.a != r->a) || (r->kind == H_SEMAPHORE && (now.a != r->a || now.b != r->b))) {
        if (*slot && now.kind != H_OTHER)
            CloseHandle(*slot);
        *slot = r->kind == H_EVENT ? CreateEventW(NULL, r->a == 0, FALSE, NULL)
              : r->kind == H_SEMAPHORE ? CreateSemaphoreW(NULL, r->a, r->b, NULL)
              : r->kind == H_FILE ? open_file(r) : NULL;
        if (*slot == INVALID_HANDLE_VALUE)
            *slot = NULL;
    }
    if (r->kind == H_EVENT) {
        if (r->b) SetEvent(*slot); else ResetEvent(*slot);
    } else if (r->kind == H_FILE) {
        pos.QuadPart = r->pos;
        SetFilePointerEx(*slot, pos, NULL, FILE_BEGIN);
    }
}

static void restore_handles(const HandleRec *r, uint32_t n)
{
    HANDLE *table; KernelEvent *ev; uint32_t *top, j = 0;
    int table_n, ev_n, i;

    xbox_KernelStateHandles(&table, &table_n, &ev, &ev_n, &top);
    for (i = 0; i < table_n + ev_n; i++) {      /* the records are in this order */
        int in_table = i < table_n, k = in_table ? i : i - table_n;
        HANDLE *slot = in_table ? &table[k] : &ev[k].host;
        HandleRec none;
        const HandleRec *want = &none;

        if (j < n && r[j].table == (uint32_t)in_table && r[j].index == (uint32_t)k)
            want = &r[j++];
        else if (!*slot)
            continue;
        else
            memset(&none, 0, sizeof none);
        restore_handle(slot, want);
        if (!in_table) {
            ev[k].guest_va = want->guest_va;
            ev[k].in_use = want->in_use;
            if (want->in_use && (uint32_t)k >= *top)
                *top = (uint32_t)k + 1;
        }
    }
}

/* ---- The state as one block of bytes ------------------------------------- */

#define STATE_MAGIC   0x54535856u   /* "VXST" */
#define STATE_VERSION 1u            /* raise it when any walk below changes */

/* 1 for the European build, so its states stay valid; another build of the game gets its own. */
static uint32_t state_version(void)
{
    extern const uint32_t vexx_build;
    return STATE_VERSION ^ (vexx_build - 0x3E48283Au);
}

typedef struct {
    uint32_t magic, version, header;
    uint32_t esp;
    uint64_t fixed, packed, sum;
    uint32_t handles;
    uint32_t tick;
    uint64_t tsc;
    uint32_t thumb[VEXX_THUMB_W * VEXX_THUMB_H];
} StateHeader;

static uint8_t *s_at;
static uint64_t s_count;

static void io_count(void *p, size_t n) { (void)p; s_count += n; }
static void io_save(void *p, size_t n)  { memcpy(s_at, p, n); s_at += n; }
static void io_load(void *p, size_t n)  { memcpy(p, s_at, n); s_at += n; }

static void walk(StateIo io)
{
    xbox_RegisterStateWalk(io);
    xbox_MemoryStateWalk(io);
    xbox_KernelStateWalk(io);
    nv2a_pb_exec_state_walk(io);
    xbox_OhciStateWalk(io);
    mcpx_apu_state_walk(io);
}

static uint64_t fixed_size(void)
{
    s_count = 0;
    walk(io_count);
    return s_count;
}

static uint64_t checksum(const uint8_t *p, uint64_t n)
{
    uint64_t h = 14695981039346656037ull, w;
    for (; n >= 8; p += 8, n -= 8) {
        memcpy(&w, p, 8);
        h = (h ^ w) * 1099511628211ull;
        h ^= h >> 32;
    }
    while (n--)
        h = (h ^ *p++) * 1099511628211ull;
    return h;
}

/* Both return NULL or why it did not work, in words for the player. */
const char *vexx_state_save(const char *path, const uint32_t *thumb)
{
    const char *why = vexx_tr("Nicht genug Arbeitsspeicher", "Not enough memory");
    StateHeader *hd = calloc(1, sizeof *hd);
    uint32_t n = list_handles(NULL, 0);
    uint64_t fixed = fixed_size(), total = fixed + (uint64_t)n * sizeof(HandleRec);
    uint8_t *raw = malloc(total), *packed = malloc(total);
    COMPRESSOR_HANDLE c = NULL;
    SIZE_T got = 0;
    char tmp[MAX_PATH];
    FILE *f = NULL;

    if (!hd || !raw || !packed)
        goto out;
    if (xbox_KernelStateBusy()) {
        why = vexx_tr("Hier geht Speichern gerade nicht", "Saving does not work here right now");
        goto out;
    }
    s_at = raw;
    walk(io_save);
    list_handles((HandleRec *)(raw + fixed), n);
    hd->magic = STATE_MAGIC;
    hd->version = state_version();
    hd->header = sizeof *hd;
    hd->esp = g_esp;
    hd->fixed = fixed;
    hd->handles = n;
    hd->tick = s_tick;
    hd->tsc = s_tsc;
    hd->sum = checksum(raw, total);
    memcpy(hd->thumb, thumb, sizeof hd->thumb);
    if (!CreateCompressor(COMPRESS_ALGORITHM_XPRESS, NULL, &c) || !Compress(c, raw, total, packed, total, &got)) {
        why = vexx_tr("Der Spielstand ließ sich nicht packen", "The state could not be packed");
        goto out;
    }
    hd->packed = got;

    /* Next to the old file first: a full disk must not cost the old state. */
    why = vexx_tr("Die Datei ließ sich nicht schreiben", "The file could not be written");
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    f = fopen(tmp, "wb");
    if (!f)
        goto out;
    if (fwrite(hd, sizeof *hd, 1, f) != 1 || fwrite(packed, 1, got, f) != got || fflush(f)) {
        fclose(f);
        DeleteFileA(tmp);
        goto out;
    }
    fclose(f);
    if (MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        why = NULL;
out:
    if (c)
        CloseCompressor(c);
    free(hd);
    free(raw);
    free(packed);
    return why;
}

static int read_header(FILE *f, StateHeader *hd)
{
    return fread(hd, sizeof *hd, 1, f) == 1 && hd->magic == STATE_MAGIC && hd->version == state_version()
           && hd->header == sizeof *hd;
}

const char *vexx_state_load(const char *path)
{
    const char *why = vexx_tr("Der Platz ist leer", "This slot is empty");
    StateHeader *hd = malloc(sizeof *hd);
    uint8_t *raw = NULL, *packed = NULL;
    DECOMPRESSOR_HANDLE c = NULL;
    uint64_t total;
    SIZE_T got = 0;
    uint32_t i;
    FILE *f = fopen(path, "rb");

    if (!f || !hd)
        goto out;
    why = vexx_tr("Der Spielstand passt nicht zu dieser Version", "The state does not fit this version");
    if (!read_header(f, hd) || hd->esp != g_esp || hd->fixed != fixed_size() || hd->handles > 65536)
        goto out;
    total = hd->fixed + (uint64_t)hd->handles * sizeof(HandleRec);
    why = vexx_tr("Der Spielstand ist beschädigt", "The state is damaged");
    if (hd->packed > total)
        goto out;
    raw = malloc(total);
    packed = malloc(hd->packed);
    if (!raw || !packed || fread(packed, 1, hd->packed, f) != hd->packed
        || !CreateDecompressor(COMPRESS_ALGORITHM_XPRESS, NULL, &c)
        || !Decompress(c, packed, hd->packed, raw, total, &got) || got != total
        || checksum(raw, total) != hd->sum)
        goto out;
    for (i = 0; i < hd->handles; i++) {         /* before anything changes */
        const HandleRec *r = (const HandleRec *)(raw + hd->fixed) + i;
        if (r->kind == H_FILE && GetFileAttributesW(r->path) == INVALID_FILE_ATTRIBUTES) {
            why = vexx_tr("Eine Datei des Spiels fehlt", "A file of the game is missing");
            goto out;
        }
    }
    s_at = raw;
    walk(io_load);
    restore_handles((const HandleRec *)(raw + hd->fixed), hd->handles);
    s_tick = hd->tick;
    s_tsc = hd->tsc;
    why = NULL;
out:
    if (c)
        CloseDecompressor(c);
    if (f)
        fclose(f);
    free(hd);
    free(raw);
    free(packed);
    return why;
}

/* The picture and the date of a state; 0 when there is none to load. */
int vexx_state_info(const char *path, uint32_t *thumb, SYSTEMTIME *when)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    SYSTEMTIME utc;
    StateHeader *hd = malloc(sizeof *hd);
    FILE *f = fopen(path, "rb");
    int ok = hd && f && read_header(f, hd) && GetFileAttributesExA(path, GetFileExInfoStandard, &a);

    if (ok) {
        memcpy(thumb, hd->thumb, sizeof hd->thumb);
        FileTimeToSystemTime(&a.ftLastWriteTime, &utc);
        SystemTimeToTzSpecificLocalTime(NULL, &utc, when);
    }
    if (f)
        fclose(f);
    free(hd);
    return ok;
}
