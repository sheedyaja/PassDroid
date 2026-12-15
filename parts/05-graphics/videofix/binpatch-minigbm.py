#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Binary stopgap for the YV12 video crash: patches ONE known build of /vendor/lib/libminigbm_gralloc_gd.so
# (sha256 a0361133...6027, the one in gpu2/ and v3/ vendor.img) so that gbm_mesa_bo_create() gives
# formats Mesa's GBM cannot allocate (YV12, NV12, ...) a luma stride aligned to 64 bytes, as the source
# patch 0014-gbm_mesa-align-stride-of-spoofed-formats.patch does. Refuses any other input.
# Usage: binpatch-minigbm.py IN.so OUT.so
import hashlib, struct, sys

ORIG_SHA = "a0361133b157efb90b605045e64e3753cf71010c6a92884fdc75d35cd8ba6027"
TEXT_BIAS = 0x1000          # r-x LOAD: file offset = vaddr - 0x1000
START, END = 0x10868, 0x108ac

# Original bytes 0x10868..0x108ab: mov r0,r6; cbnz r6; ldrd r1,r2,[sp,#44]; mov r0,r11; mov r3,r10;
# blx drv_bo_from_format@plt; total_size ALIGN; stm alloc_args; drv_logv("Unable to allocate ...").
ORIG = bytes.fromhex(
    "3046" "06bb" "dde90b12" "5846" "5346" "01f094ec"
    "dbf86000" "6142" "0baa" "2044" "0138" "0840" "0121" "cbf86000" "8df83910" "23c2"
    "9048" "4ff4c373" "7844" "cde9000a" "0020" "8d49" "8e4a" "7944" "7a44" "01f09aeb")

def blx_t2(addr, target):
    imm = target - ((addr + 4) & ~3)
    assert imm % 4 == 0 and -(1 << 24) <= imm < (1 << 24)
    s = (imm >> 24) & 1; i1 = (imm >> 23) & 1; i2 = (imm >> 22) & 1
    h, l = (imm >> 12) & 0x3ff, (imm >> 2) & 0x3ff
    j1, j2 = (1 - i1) ^ s, (1 - i2) ^ s
    return struct.pack("<HH", 0xF000 | s << 10 | h, 0xC000 | j1 << 13 | j2 << 11 | l << 1)

PLT_DRV_BO_FROM_FORMAT = 0x121a0
assert blx_t2(0x10874, PLT_DRV_BO_FROM_FORMAT) == bytes.fromhex("01f094ec")  # encoder check vs original

NEW = (bytes.fromhex(
    "06bb"          # 10868 cbnz r6, 0x108ac      (gbm-supported format: original path)
    "0b99"          # 1086a ldr  r1, [sp, #0x2c]  (alloc_args.width)
    "0c9a"          # 1086c ldr  r2, [sp, #0x30]  (alloc_args.height)
    "3f31"          # 1086e adds r1, #63
    "21f03f01"      # 10870 bic  r1, r1, #63      (stride = ALIGN(width, 64))
    "5846"          # 10874 mov  r0, r11          (bo)
    "5346")         # 10876 mov  r3, r10          (format)
    + blx_t2(0x10878, PLT_DRV_BO_FROM_FORMAT) +   # 10878 blx drv_bo_from_format@plt
    bytes.fromhex(
    "dbf86000" "6142" "0baa" "2044" "0138" "0840" "0121" "cbf86000" "8df83910" "23c2"
                    # 1087c..10897 unchanged logic: total_size = ALIGN(total_size, size_align); 1D R8 args
    "09e0"))        # 10898 b 0x108ac             (verbose log call dropped to make room)
NEW += bytes.fromhex("00bf") * ((END - START - len(NEW)) // 2)   # nop fill, unreachable
assert len(NEW) == END - START == len(ORIG)

def main():
    src, dst = sys.argv[1], sys.argv[2]
    data = bytearray(open(src, "rb").read())
    sha = hashlib.sha256(data).hexdigest()
    if sha != ORIG_SHA:
        sys.exit(f"refusing: {src} sha256 {sha} is not the known build {ORIG_SHA}")
    off = START - TEXT_BIAS
    if data[off:off + len(ORIG)] != ORIG:
        sys.exit("refusing: bytes at 0x10868 do not match the expected code")
    data[off:off + len(NEW)] = NEW
    open(dst, "wb").write(data)
    print(f"wrote {dst} sha256 {hashlib.sha256(data).hexdigest()}")

if __name__ == "__main__":
    main()
