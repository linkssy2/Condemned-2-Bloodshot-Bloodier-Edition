#include "rexliveless_guest_fixture.h"

int main() {
  image.title_id = 0x534507D3;
#define REX_ROUTE(name, ordinal) kernel::RegisterExport(kernel::Library::Xam, ordinal, Original);
#include "guest_exports.inc"
#undef REX_ROUTE
  kernel::RegisterExport(kernel::Library::Xam, 0x20A, OfflineXuid);
  kernel::RegisterExport(kernel::Library::Xam, 0x227, OfflineInfo);
  kernel::RegisterExport(kernel::Library::Xam, 0x262, OfflineCreator);
  InstallExports(); InstallExports();
  assert(!ValidRange(0, 1)); assert(!ValidRange(0xFFFFFFF0, 32)); assert(!ValidRange(0xEFF0, 32));
  assert(ValidRange(0x2000, 16));
  bool threw = false;
  try { Store64(At(0xEFFC), 0); } catch (const InvalidMemory&) { threw = true; }
  assert(threw);
  assert(Invoke(0x20A, {0, 2, 0x2000}) == 0 && kernel::R64(0x2000) == xam::kOfflineXuid);
  assert(Invoke(0x3, {0, 2, 2, 17}) == 0xBEEF);
  assert(Invoke(0x1F7, {0xFB, 0xB0008, 0, 0x2000, 8}) == 0xBEEF);

  auto backend = CreateMockBackend("out/tests/rexliveless-fixture");
  bool signed_in = false;
  backend->SignIn("Fixture", "fixture", [&](const Result& r) { signed_in = r.ok; }); backend->Update(2.0);
  assert(signed_in); live::Attach(0, backend.get());
  // Online interception must still forward achievement writes to the SDK store.
  assert(Invoke(0x1F7, {0xFB, 0xB0008, 0, 0x2000, 8}) == 0xBEEF);
  assert(Invoke(0x20A, {0, 1, 0x2000}) == 0 && kernel::R64(0x2000) == xam::kOfflineXuid);
  assert(Invoke(0x20A, {0, 2, 0x2000}) == 0 && kernel::R64(0x2000) == backend->Snapshot().me.xuid);
  assert(Invoke(0x20A, {0, 2, 0xEFFC}) == 87);
  assert(Invoke(0x227, {0, 1, 0x2000}) == 0 && kernel::R64(0x2000) == xam::kOfflineXuid && kernel::R32(0x200C) == 2);
  assert(Invoke(0x262, {0, 0, 0x2100, 0x2108, 0}) == 0 && kernel::R64(0x2108) == xam::kOfflineXuid);
  assert(Invoke(0x5, {0, 0x1234, 2}) == 0xBEEF); // pre-sign-in SDK socket still uses its original table.

  auto event = std::make_shared<kernel::Object>(kernel::ObjType::Event);
  const auto event_handle = kernel::NewHandle(event);
  current = std::make_shared<kernel::Thread>();
  current->kthread = 0x4000;
  Fill(At(0x2200), 0, 28); kernel::W32(0x220C, event_handle); kernel::W32(0x2210, 0x12345678); kernel::W32(0x2214, 0x87654321);
  assert(StartOverlapped(0x2200));
  auto complete = std::async(std::launch::async, [] { CompleteOverlapped(0x2200, 5, 0x80070005, 7); }); complete.get();
  assert(event->signal == 1 && kernel::R32(0x2200) == 5 && kernel::R32(0x2204) == 7 && kernel::R32(0x2218) == 0x80070005);
  assert(current->apcs.size() == 1 && current->apcs[0][3] == 0x87654321);

  auto owned = std::make_unique<enumerator::StaticEnumerator>(2, 4);
  Store32(owned->AppendItem(), 11); Store32(owned->AppendItem(), 22);
  const auto count_before = allocations.size();
  auto handle = enumerator::Create(std::move(owned), 0, 0xFC, 1, 2, 0);
  assert(handle && Invoke(0x250, {handle, 0, 0x2400, 4, 0x2300, 0}) == 122);
  assert(Invoke(0x250, {handle, 0, 0x2400, 8, 0x2300, 0}) == 0 && kernel::R32(0x2300) == 2);
  assert(kernel::R32(0x2400) == 11 && kernel::R32(0x2404) == 22);
  assert(Invoke(0x250, {handle, 0, 0x2400, 8, 0x2300, 0}) == 18);
  assert(kernel::CloseHandle(handle) && allocations.size() == count_before);

  const uint32_t receiver = Invoke(3, {0, 2, 2, 17}), sender = Invoke(3, {0, 2, 2, 17});
  assert(receiver != 0xFFFFFFFF && sender != 0xFFFFFFFF);
  Fill(At(0x2500), 0, 16); Store16(At(0x2500), 2); Store32(At(0x2504), 0x7F000001);
  assert(Invoke(0xB, {0, receiver, 0x2500, 16}) == 0);
  Store32(At(0x2600), 16); assert(Invoke(9, {0, receiver, 0x2500, 0x2600}) == 0);
  const uint16_t port = Load16(At(0x2502)); assert(port); Store32(At(0x2504), 0x7F000001);
  Store32(At(0x2700), 1); assert(Invoke(6, {0, receiver, 0x8004667E, 0x2700}) == 0);
  Copy(At(0x2800), "fixture", 7); assert(Invoke(0x18, {0, sender, 0x2800, 7, 0, 0x2500, 16}) == 7);
  uint32_t got = 0xFFFFFFFF;
  for (int i = 0; i < 50 && got == 0xFFFFFFFF; ++i) { got = Invoke(0x14, {0, receiver, 0x2900, 32, 0, 0, 0}); if (got == 0xFFFFFFFF) std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
  assert(got == 7 && std::memcmp(At(0x2900), "fixture", 7) == 0);
  assert(Invoke(0x16, {0, sender, 0xEFFC, 16, 0}) == 0xFFFFFFFF && Invoke(0x1B, {}) == 10014);
  Store32(At(0x2700), 0); assert(Invoke(6, {0, receiver, 0x8004667E, 0x2700}) == 0); // restore default blocking mode
  Store32(At(0x2A00), 32); Store32(At(0x2A04), 0x2900); Fill(At(0x2B00), 0, 20); Store32(At(0x2B10), event_handle);
  assert(Invoke(0x15, {0, receiver, 0x2A00, 1, 0x2604, 0x2704, 0, 0, 0x2B00, 0}) == 0xFFFFFFFF);
  assert(Invoke(0x1B, {}) == 997 && event_state == 0);
  assert(Invoke(0x18, {0, sender, 0x2800, 7, 0, 0x2500, 16}) == 7);
  for (int i = 0; i < 100 && !event_state.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  assert(event_state && kernel::R32(0x2B00) == 0 && kernel::R32(0x2B04) == 7);
  assert(std::memcmp(At(0x2900), "fixture", 7) == 0);
  assert(Invoke(4, {0, receiver}) == 0 && Invoke(4, {0, sender}) == 0);

  // A signed-in fixture with no server token must never report a published session.
  Fill(At(0x3000), 0, 32); Store32(At(0x3000), 123); Store32(At(0x3004), 1); Store32(At(0x3014), 0x3100);
  assert(Invoke(0x1F7, {0xFB, 0xB0010, 0, 0x3000, 32}) == 0x8007065B);
  assert(kernel::R32(0x4160) == 1627);
  Fill(At(0x3000), 0, 32); Store32(At(0x3008), 10); Store32(At(0x3018), 512); Store32(At(0x301C), 0x5000);
  assert(Invoke(0x1F7, {0xFB, 0xB0016, 0, 0x3000, 32}) == 0x8007065B); // actual title search message
  assert(Invoke(0x1F7, {0xFB, 0xB001A, 0, 0x3000, 32}) == 0x80070032); // arbitration cannot fake success
  assert(Invoke(0x1F4, {0xFC, 0x58099, 0, 0}) == 0x80070032);
  assert(Invoke(0x1F7, {0xFB, 0xB001A, 0x2200, 0x3000, 32}) == 997);
  assert(kernel::R32(0x2200) == 50 && kernel::R32(0x2218) == 0x80070032 && event_state == 1);
  assert(kernel::R32(0x4160) == 0);
  assert(Invoke(0x1F7, {0xFB, 0xB0010, 0, 0xEFFC, 32}) == 0x80070057);
  assert(Invoke(0x1F7, {0xFB, 0xB0010, 0xEFFC, 0x3000, 32}) == 0x80070057);
  // Joiner membership is local until the host publishes it; exercise slot accounting without a server.
  Fill(At(0x3000), 0, 32); Store32(At(0x3000), 124); Store32(At(0x3008), 1); Store32(At(0x300C), 1);
  assert(Invoke(0x1F7, {0xFB, 0xB0010, 0, 0x3000, 28}) == 0);
  Store32(At(0x3004), 1); Store32(At(0x3008), 0x3400); Store32(At(0x300C), 0); Store32(At(0x3010), 0x3500);
  Store64(At(0x3400), 0x9000000000000001); Store32(At(0x3500), 1);
  assert(Invoke(0x1F7, {0xFB, 0xB0012, 0, 0x3000, 20}) == 0);
  assert(Invoke(0x1F7, {0xFB, 0xB0012, 0, 0x3000, 20}) == 0); // duplicate member
  Store64(At(0x3400), 0x9000000000000002);
  assert(Invoke(0x1F7, {0xFB, 0xB0012, 0, 0x3000, 20}) == 0); // private full, use public
  Store64(At(0x3400), 0x9000000000000003);
  assert(Invoke(0x1F7, {0xFB, 0xB0012, 0, 0x3000, 20}) == 0x80070008);
  Store64(At(0x3400), 0x9000000000000002);
  assert(Invoke(0x1F7, {0xFB, 0xB0013, 0, 0x3000, 16}) == 0);
  Store64(At(0x3400), 0x9000000000000003);
  assert(Invoke(0x1F7, {0xFB, 0xB0012, 0, 0x3000, 20}) == 0);
  live::Attach(0, nullptr);
  assert(Invoke(0x1F7, {0xFB, 0xB0014, 0, 0x3000, 8}) == 0x800704DD);
  live::Attach(0, backend.get());
  Store64(At(0x7060), 0); // This fixture joiner's session-info XNKID is zero.
  assert(Invoke(0x45, {0, 0x7060, 0, 0, 0, 1}) == 0);
  assert(Invoke(0x1F7, {0xFB, 0xB0011, 0, 0x3000, 4}) == 0);
  assert(Invoke(0x1F7, {0xFB, 0xB0014, 0, 0x3000, 8}) == 0x80070006);
  // The title reads XNQOSINFO entries with a 24-byte stride; one result hides a wrong stride.
  Store64(At(0x7000), 1); Store64(At(0x7010), 2);
  Copy(At(0x7020), "first", 5); Copy(At(0x7030), "second", 6);
  assert(Invoke(0x45, {0, 0x7000, 0x7020, 5, 0, 5}) == 0);
  assert(Invoke(0x45, {0, 0x7010, 0x7030, 6, 0, 5}) == 0);
  Store32(At(0x7040), 0x7000); Store32(At(0x7044), 0x7010); Store32(At(0x7048), 0x7060);
  assert(Invoke(0x46, {0, 3, 0, 0x7040, 0, 0, 0, 0, 4, 0, 0, event_handle, 0x7050}) == 0);
  const uint32_t qos = Load32(At(0x7050));
  assert(Load32(At(qos)) == 3 && (At(qos)[8] & 2) && (At(qos)[8 + 24] & 2));
  assert(!(At(qos)[8 + 48] & 2)); // Deleted session cannot retain a contacted local listener.
  assert(Load16(At(qos + 8 + 6)) == 5 && Load16(At(qos + 8 + 24 + 6)) == 6);
  assert(std::memcmp(At(Load32(At(qos + 8 + 8))), "first", 5) == 0);
  assert(std::memcmp(At(Load32(At(qos + 8 + 24 + 8))), "second", 6) == 0);
  assert(Invoke(0x48, {0, qos}) == 0);
  const uint32_t pending_socket = Invoke(3, {0, 2, 2, 17});
  assert(pending_socket != 0xFFFFFFFF);
  Store16(At(0x2502), 0);
  assert(Invoke(0xB, {0, pending_socket, 0x2500, 16}) == 0);
  assert(Invoke(0x15, {0, pending_socket, 0x2A00, 1, 0x2604, 0x2704, 0, 0, 0x2B00, 0}) == 0xFFFFFFFF);
  assert(kernel::R32(0x2B00) == 997 && !event_state);
  std::atomic<bool> stopped{false}; assert(RunAsync([&] { WaitForStop(std::chrono::seconds(20)); stopped = true; }));
  Shutdown(); Shutdown(); assert(stopped && !RunAsync([] {}));
  assert(kernel::R32(0x2B00) == 995 && event_state);
  live::Attach(0, nullptr);
  assert(Invoke(3, {0, 2, 2, 17}) == 0xBEEF);
  std::puts("PASS: memory bounds, original export fallback, identity/save ownership, event/APC completion, enumerators, native loopback UDP, socket errors, session failure, joined shutdown");
}
