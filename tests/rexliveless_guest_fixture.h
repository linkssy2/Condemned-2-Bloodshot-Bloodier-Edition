#pragma once
// Isolated ABI fixture. No game image, account server, production credentials or production writes.
#include <cassert>
#include <chrono>
#include <cstdio>
#include <map>
#include <future>
#include <set>
#include <thread>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "guest.h"
#include "enumerator.h"
#include "live.h"
#include "net.h"
#include "xam/xam.h"
#include "http.h"
using namespace rexglue_guide;
using namespace rexglue_guide::guest;
namespace {
constexpr size_t memory_size = 1024 * 1024;
uint8_t* ReserveMemory() {
#ifdef _WIN32
  auto* p = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x100000000ull, MEM_RESERVE, PAGE_NOACCESS));
  assert(p && VirtualAlloc(p, memory_size, MEM_COMMIT, PAGE_READWRITE));
#else
  auto* p = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  assert(p != MAP_FAILED && mprotect(p, memory_size, PROT_READ | PROT_WRITE) == 0);
#endif
  return p;
}
std::map<uint32_t, kernel::ExportFn> exports;
std::map<uint32_t, kernel::ObjectRef> objects;
std::set<uint32_t> allocations;
uint32_t next_handle = 100, next_alloc = 0x30000;
thread_local kernel::ThreadRef current;
std::mutex fixture_mutex;
std::atomic<int> event_state{0};
xex::Image image;
void Original(PPCContext& ctx, uint8_t*) { ctx.r[3] = 0xBEEF; }
void OfflineXuid(PPCContext& ctx, uint8_t*) { kernel::W64(uint32_t(ctx.r[5]), xam::kOfflineXuid); ctx.r[3] = 0; }
void OfflineInfo(PPCContext& ctx, uint8_t*) {
  auto* p = At(uint32_t(ctx.r[5]), 40); Fill(p, 0, 40); Store64(p, xam::kOfflineXuid); Store32(p + 12, 1); ctx.r[3] = 0;
}
void OfflineCreator(PPCContext& ctx, uint8_t*) {
  kernel::W32(uint32_t(ctx.r[5]), 1); kernel::W64(uint32_t(ctx.r[6]), xam::kOfflineXuid); ctx.r[3] = 0;
}
uint32_t Invoke(uint32_t ordinal, std::initializer_list<uint32_t> args) {
  PPCContext ctx{}; ctx.r[1] = 0x10000;
  uint32_t i = 0;
  for (uint32_t value : args) {
    if (i < 8) ctx.r[3 + i] = value; else kernel::W32(0x10000 + 0x54 + (i - 8) * 8, value);
    ++i;
  }
  auto fn = kernel::FindExport(kernel::Library::Xam, ordinal); assert(fn); fn(ctx, kernel::g_base); return uint32_t(ctx.r[3]);
}
}
namespace kernel {
uint8_t* g_base = ReserveMemory();
void RegisterExport(Library, uint32_t ordinal, ExportFn fn) { exports[ordinal] = fn; }
ExportFn FindExport(Library, uint32_t ordinal) { auto it = exports.find(ordinal); return it == exports.end() ? nullptr : it->second; }
uint32_t NewHandle(ObjectRef object) { std::lock_guard lock(fixture_mutex); uint32_t h = next_handle++; objects[h] = std::move(object); return h; }
ObjectRef FromHandle(uint32_t h) { std::lock_guard lock(fixture_mutex); auto it = objects.find(h); return it == objects.end() ? nullptr : it->second; }
bool CloseHandle(uint32_t h) { std::lock_guard lock(fixture_mutex); return objects.erase(h) != 0; }
ThreadRef CurrentRef() { return current; }
int32_t SetEvent(Object& event) { event.signal = 1; event_state = 1; return 0; }
int32_t ResetEvent(Object& event) { event.signal = 0; event_state = 0; return 0; }
void QueueApc(Thread& thread, uint32_t routine, uint32_t a, uint32_t b, uint32_t c) {
  std::lock_guard lock(thread.apc_lock); thread.apcs.push_back({routine, a, b, c});
}
const xex::Image& LoadedImage() { return image; }
}
namespace mem {
bool IsCommitted(uint32_t address) { return address >= 0x1000 && address < memory_size && (address & ~0xFFFu) != 0xF000; }
uint32_t AllocSystem(uint32_t size, uint32_t align) {
  next_alloc = (next_alloc + align - 1) & ~(align - 1);
  if (!size || next_alloc + size > memory_size) return 0;
  const uint32_t address = next_alloc; next_alloc += size; allocations.insert(address); return address;
}
void FreeSystem(uint32_t address) { allocations.erase(address); }
}
namespace xam { void Notify(uint32_t, uint32_t) {} }
namespace logx { void Write(Level, const char*, ...) {} }
namespace rexglue_guide::live {
void RequestGamercard(uint64_t) {}
void RequestSignIn() {}
std::string LeaderboardBlockReason() { return {}; }
std::string LeaderboardBlocked() { return {}; }
const std::string& Build() { static const std::string value = "fixture"; return value; }
}
#ifndef C2_FIXTURE_REAL_HTTP
namespace rexglue_guide::http {
Response Request(const Endpoint&, const std::string&, const std::string&, const std::string&, const std::string&,
                 const std::string&, int) { return {503, "", "fixture unavailable"}; }
}
#endif
extern "C" REX_FUNC(__imp__XamShowKeyboardUI) { CallOriginal("__imp__XamShowKeyboardUI", ctx, base); }

