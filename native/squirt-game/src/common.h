// Shared includes and small utilities for SquirtGameMod.dll.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#define SQUIRTMOD_VERSION "0.1.0"

namespace mod {

// %LOCALAPPDATA%\ModDeck\SquirtGameMod (created on first use). Holds the log and settings.
const std::wstring& DataDir();

void LogInit();
void Log(const char* fmt, ...);
// The last log lines, newest last (shown in the menu's Misc tab).
std::vector<std::string> RecentLog(size_t max);

// Monotonic seconds.
double Now();

std::string Narrow(const std::wstring& w);
std::wstring Widen(const std::string& s);

// Runs fn(ctx) and swallows any structured exception (access violation etc.).
// Returns false if fn faulted. Used around game calls so a bad call can't crash the game.
bool SafeCall(void (*fn)(void*), void* ctx);
// Where the last fault caught by SafeCall on this thread happened ("exception 0x... at Module.dll+0x...").
std::string LastFault();

}  // namespace mod

#define LOG(...) ::mod::Log(__VA_ARGS__)
