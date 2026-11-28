// Hooks for default.xex. A strong definition replaces the recompiled function at that address, for example:
//
// #include "xdk/hle.h"
//
// PPC_EXTERN_FUNC(__imp__sub_82012345);
// PPC_FUNC(sub_82012345) {
//     __imp__sub_82012345(ctx, base);  // the original
// }

#include "xdk/hle.h"

PPC_EXTERN_FUNC(__imp__sub_82665018);
PPC_EXTERN_FUNC(__imp__sub_8265EAC0);

// TU 0x201: the host supplies vertical blanks; keep XDK 6534's queue and callbacks.
PPC_FUNC(sub_82665018) {
    if (uint32_t(ctx.r[3]) == 0) {
        ctx.r[3] = ctx.r[4];
        __imp__sub_8265EAC0(ctx, base);
    } else {
        __imp__sub_82665018(ctx, base);
    }
}

// The native renderer owns display flips; the guest still retires its queued record.
bool HostDisplaysQueuedFrame(PPCContext&, uint8_t*) { return true; }

// XDK 6534's fence routine writes completion when this CPU-fence branch is on.
void EnableCpuFences(PPCContext& ctx, uint8_t*) {
    const uint32_t device = uint32_t(ctx.r[31]);
    kernel::W8(device + 0x2ABD, kernel::R8(device + 0x2ABD) | 2);
}
