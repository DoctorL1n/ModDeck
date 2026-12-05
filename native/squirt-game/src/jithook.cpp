#include "jithook.h"

#include <MinHook.h>
#include <tlhelp32.h>

#include <cstring>

#include "hde/hde64.h"

namespace mod::jithook {
namespace {

constexpr size_t kJumpSize = 14;  // jmp qword ptr [rip+0]; dq address

void WriteJump(uint8_t* at, const void* to) {
  at[0] = 0xFF;
  at[1] = 0x25;
  memset(at + 2, 0, 4);
  const uint64_t addr = reinterpret_cast<uint64_t>(to);
  memcpy(at + 6, &addr, sizeof(addr));
}

// How many bytes of whole instructions at `code` cover kJumpSize, or 0 if they can't be moved as they
// are (relative branches, rip-relative operands, or the function ends first).
size_t StolenLength(const uint8_t* code) {
  size_t len = 0;
  while (len < kJumpSize) {
    hde64s hs;
    const unsigned n = hde64_disasm(code + len, &hs);
    if (n == 0 || (hs.flags & F_ERROR)) return 0;
    if (hs.flags & F_RELATIVE) return 0;
    if ((hs.flags & F_MODRM) && hs.modrm_mod == 0 && hs.modrm_rm == 5) return 0;  // [rip+disp32]
    const uint8_t op = hs.opcode;
    if (op == 0xC3 || op == 0xC2 || op == 0xCC || op == 0xE9 || op == 0xEB) return 0;
    if (op == 0xFF && (hs.modrm_reg == 4 || hs.modrm_reg == 5)) return 0;  // indirect jmp
    len += n;
  }
  return len;
}

// Other threads are suspended while the patch is written. A thread stopped inside the bytes being
// replaced is moved to the same instruction in the trampoline (they're copied unchanged).
struct Frozen {
  HANDLE handles[2048];
  int count = 0;
};

void Freeze(Frozen& fz, const uint8_t* from, size_t len, const uint8_t* tramp) {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE) return;
  const DWORD pid = GetCurrentProcessId(), self = GetCurrentThreadId();
  THREADENTRY32 te;
  te.dwSize = sizeof(te);
  if (Thread32First(snap, &te)) {
    do {
      if (te.th32OwnerProcessID != pid || te.th32ThreadID == self || fz.count >= 2048) continue;
      HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, te.th32ThreadID);
      if (!h) continue;
      if (SuspendThread(h) == static_cast<DWORD>(-1)) {
        CloseHandle(h);
        continue;
      }
      CONTEXT c;
      memset(&c, 0, sizeof(c));
      c.ContextFlags = CONTEXT_CONTROL;
      if (GetThreadContext(h, &c)) {
        const uintptr_t rip = static_cast<uintptr_t>(c.Rip), start = reinterpret_cast<uintptr_t>(from);
        if (rip >= start && rip < start + len) {
          c.Rip = reinterpret_cast<uintptr_t>(tramp) + (rip - start);
          SetThreadContext(h, &c);
        }
      }
      fz.handles[fz.count++] = h;
    } while (Thread32Next(snap, &te));
  }
  CloseHandle(snap);
}

void Unfreeze(Frozen& fz) {
  for (int i = 0; i < fz.count; ++i) {
    ResumeThread(fz.handles[i]);
    CloseHandle(fz.handles[i]);
  }
  fz.count = 0;
}

bool AbsoluteHook(void* target, void* detour, void** original, std::string* how) {
  uint8_t* t = static_cast<uint8_t*>(target);
  const size_t len = StolenLength(t);
  if (len == 0) {
    *how = "can't relocate the method's first instructions";
    return false;
  }
  auto* tramp = static_cast<uint8_t*>(
      VirtualAlloc(nullptr, len + kJumpSize + 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
  if (!tramp) {
    *how = "out of memory";
    return false;
  }
  memcpy(tramp, t, len);
  WriteJump(tramp + len, t + len);
  FlushInstructionCache(GetCurrentProcess(), tramp, len + kJumpSize);

  uint8_t patch[64];
  WriteJump(patch, detour);
  memset(patch + kJumpSize, 0x90, len - kJumpSize);  // nop out the rest of the last moved instruction

  DWORD old = 0;
  if (!VirtualProtect(t, len, PAGE_EXECUTE_READWRITE, &old)) {
    VirtualFree(tramp, 0, MEM_RELEASE);
    *how = "can't write to the method's code";
    return false;
  }
  *original = tramp;  // set first: the detour may run as soon as threads resume
  static Frozen fz;
  Freeze(fz, t, len, tramp);
  memcpy(t, patch, len);
  FlushInstructionCache(GetCurrentProcess(), t, len);
  Unfreeze(fz);
  VirtualProtect(t, len, old, &old);
  char buf[64];
  snprintf(buf, sizeof(buf), "absolute jump (%zu bytes moved)", len);
  *how = buf;
  return true;
}

}  // namespace

bool Install(void* target, void* detour, void** original, std::string* how) {
  MH_STATUS s = MH_CreateHook(target, detour, original);
  if (s == MH_OK) s = MH_EnableHook(target);
  if (s == MH_OK) {
    *how = "MH_OK";
    return true;
  }
  if (s != MH_ERROR_MEMORY_ALLOC) {
    *how = MH_StatusToString(s);
    return false;
  }
  return AbsoluteHook(target, detour, original, how);
}

}  // namespace mod::jithook
