"""Verify the checkpoint observer against the exact TU and generated splice."""
from pathlib import Path
import tomllib

from xdk_probe import Image

image = Image("evidence/updated-image.bin")
words = {
    0x822D1600: 0x695D0001,  # normalized first packet bit -> r29
    0x822D161C: 0x696B0001,  # normalized second packet bit -> r11
    0x822D1620: 0x419A0034,  # preserve original pause branch
    0x822D162C: 0x419A0028,  # preserve original non-save/audio branch
    0x822DBCBC: 0x822DBE24,  # message 0xA0 client dispatch case
    0x826A18B4: 0x814A0000,  # client engine from 82932814
    0x826A18B8: 0x7F0B5040,  # compare active engine with client engine
    0x826A18C0: 0x38600000,  # equality means client context zero
    0x82354E70: 0x2F1E0005,  # shared checkpoint preparation operation5
    0x82354E74: 0x409A00B8,  # other operations bypass loading write
    0x82354E8C: 0x3BEB5E60,  # InterfaceMgr address82935E60 -> r31
    0x82354EE8: 0x39600001,  # original loading value1 -> r11
    0x82354EEC: 0x997F0584,  # only checkpoint loading store being skipped
    0x82354EF0: 0x4800003C,  # original branch to shared serialization/ack
}
for address, expected in words.items():
    actual = image.word(address)
    assert actual == expected, f"TU {address:08X}: {actual:08X} != {expected:08X}"

config = tomllib.loads(Path("config/native_input.toml").read_text())
hooks = [h for h in config["hook"] if h["at"] == 0x822D1620]
assert hooks == [{"at": 0x822D1620, "call": "C2ObserveNativeSavePause", "regs": ["r29", "r11"]}], hooks
checkpoint = [h for h in config["hook"] if h["at"] == 0x82354EEC]
assert checkpoint == [{"at": 0x82354EEC, "call": "C2SkipCheckpointLoadingFlag",
    "on_true": 0x82354EF0, "regs": ["r30", "r31"]}], checkpoint
shared = Path("generated/game/ppc_recomp_shared.h").read_text()
assert "PPC_HOST_API void C2ObserveNativeSavePause(PPCContext& ctx, uint8_t* base);" in shared
generated = Path("generated/game/ppc_recomp.14.cpp").read_text()
splice = "ctx.r[11] = r11; C2ObserveNativeSavePause(ctx, base); r11 = ctx.r[11]; r29 = ctx.r[29];"
assert splice in generated
after = generated.split(splice, 1)[1]
assert after.startswith("\n\t// 822D1620 bc 12, 26, 0x822D1654\n\tif (cr6.eq) goto loc_822D1654;")
assert "PPC_HOST_API bool C2SkipCheckpointLoadingFlag(PPCContext& ctx, uint8_t* base);" in shared
checkpoint_generated = Path("generated/game/ppc_recomp.18.cpp").read_text()
at = checkpoint_generated.index("// 82354EEC")
splice = checkpoint_generated[at-450:at+450]
assert "C2SkipCheckpointLoadingFlag(ctx, base)" in splice
assert "goto loc_82354EF0;" in splice
assert "// 82354EEC stb r11, 1412(r31)" in splice
assert "ppc_st8(PPC_DISP(r31, 1412), r11);" in splice
assert "// 82354EF0 b 0x82354F2C\n\tgoto loc_82354F2C;" in splice
before = checkpoint_generated[checkpoint_generated.index("// 82354E4C"):at]
assert "ctx.r[30] = r30;" in before
assert "ctx.r[31] = r31;" in before[before.index("// 82354E8C"):]
print("PASS: 14 exact TU words, pause/checkpoint hook ABI, scope, registers and original continuation")
