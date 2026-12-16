"""Sampling profiler for a running vexx.exe: sample.py SECONDS [TOP]

Samples the program counter of the busiest threads and names the functions
from build/vexx.pdb. Run it from the project root."""
import ctypes as C, subprocess, sys, time
from collections import Counter
from ctypes import wintypes as W

k = C.WinDLL('kernel32', use_last_error=True)
ps = C.WinDLL('psapi')
k.OpenProcess.restype = k.OpenThread.restype = k.CreateToolhelp32Snapshot.restype = W.HANDLE
for f in (k.SuspendThread, k.ResumeThread, k.CloseHandle):
    f.argtypes = [W.HANDLE]
k.GetThreadContext.argtypes = [W.HANDLE, C.c_void_p]
k.GetThreadTimes.argtypes = [W.HANDLE] + [C.c_void_p] * 4
k.Thread32First.argtypes = k.Thread32Next.argtypes = [W.HANDLE, C.c_void_p]
ps.EnumProcessModules.argtypes = [W.HANDLE, C.c_void_p, W.DWORD, C.c_void_p]

class TE(C.Structure):
    _fields_ = [(n, W.DWORD) for n in ('size', 'usage', 'tid', 'pid', 'base', 'delta', 'flags')]

def cpu(h):
    t = [C.c_uint64() for _ in range(4)]
    k.GetThreadTimes(h, *map(C.byref, t))
    return t[2].value + t[3].value

def threads(pid):
    snap, e, out = k.CreateToolhelp32Snapshot(4, 0), TE(), []
    e.size = C.sizeof(e)
    ok = k.Thread32First(snap, C.byref(e))
    while ok:
        if e.pid == pid:
            h = k.OpenThread(0x4A, False, e.tid)   # suspend, get context, query
            if h:
                out.append((e.tid, h))
        ok = k.Thread32Next(snap, C.byref(e))
    k.CloseHandle(snap)
    return out

out = subprocess.run(['tasklist', '/fi', 'imagename eq vexx.exe', '/fo', 'csv', '/nh'], capture_output=True).stdout.decode('ascii', 'replace')
pid = int(out.split('"')[3])
proc = k.OpenProcess(0x410, False, pid)
mod, need = (C.c_void_p * 1)(), W.DWORD()
ps.EnumProcessModules(proc, mod, 8, C.byref(need))
base = mod[0]
ts = threads(pid)
before = {t: cpu(h) for t, h in ts}
time.sleep(0.5)
busy = sorted(ts, key=lambda x: before[x[0]] - cpu(x[1]))[:2]
raw = C.create_string_buffer(1232 + 16)
ctx = (C.addressof(raw) + 15) & ~15
hits = {t: Counter() for t, _ in busy}
end = time.time() + float(sys.argv[1])
while time.time() < end:
    for t, h in busy:
        C.c_uint32.from_address(ctx + 0x30).value = 0x100001       # CONTEXT_CONTROL
        if k.SuspendThread(h) == 0xFFFFFFFF:
            continue
        ok = k.GetThreadContext(h, ctx)
        k.ResumeThread(h)
        if ok:
            hits[t][C.c_uint64.from_address(ctx + 0xF8).value - base] += 1
    time.sleep(0.001)

dh = C.WinDLL('dbghelp')
dh.SymInitialize.argtypes = [W.HANDLE, C.c_char_p, W.BOOL]
dh.SymLoadModuleEx.argtypes = [W.HANDLE, W.HANDLE, C.c_char_p, C.c_char_p, C.c_uint64, W.DWORD, C.c_void_p, W.DWORD]
dh.SymLoadModuleEx.restype = C.c_uint64
dh.SymFromAddr.argtypes = [W.HANDLE, C.c_uint64, C.c_void_p, C.c_void_p]
dh.SymInitialize(1, b'build', False)
dh.SymLoadModuleEx(1, None, b'build/vexx.exe', None, 0x140000000, 0, None, 0)

def symbol(rva):
    info = C.create_string_buffer(88 + 256)             # SYMBOL_INFO
    C.c_uint32.from_buffer(info, 0).value = 88
    C.c_uint32.from_buffer(info, 80).value = 256
    if 0 <= rva < 1 << 30 and dh.SymFromAddr(1, 0x140000000 + rva, None, info):
        return info[84:].split(b'\0')[0].decode()

for t, _ in busy:
    n, names = sum(hits[t].values()), Counter()
    for a, c in hits[t].items():
        name = symbol(a)
        if name:
            names[name] += c
    names['(other modules)'] = n - sum(names.values())
    print(f'thread {t}: {n} samples')
    for name, c in names.most_common(int(sys.argv[2]) if len(sys.argv) > 2 else 12):
        print(f'  {100 * c / max(n, 1):5.1f}%  {name}')
