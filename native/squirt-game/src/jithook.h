// Hooks for Mono's JIT-compiled methods.
#pragma once
#include "common.h"

namespace mod::jithook {

// Hooks `target` with MinHook. If MinHook can't find free memory within 2 GB of the target for its
// relay (common for Mono's JIT code), falls back to a 14-byte absolute jump. *original receives a
// callable copy of the original function. Returns a short status for the log.
bool Install(void* target, void* detour, void** original, std::string* how);

}  // namespace mod::jithook
