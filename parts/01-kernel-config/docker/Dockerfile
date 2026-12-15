# Build environment for part 01: merge android.config onto passport_defconfig and
# (optionally) cross-build the 32-bit ARM kernel and the out-of-tree modules.
# The release kernel is built with LLVM (README.passport.md: make ARCH=arm LLVM=1), and the
# out-of-tree module Makefiles use LLVM=1 too, so this image carries clang/lld, not GCC-cross.
FROM debian:trixie-slim
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        bc bison build-essential ca-certificates cpio flex git kmod libelf-dev libssl-dev \
        python3 rsync xz-utils lz4 clang lld llvm \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /work
