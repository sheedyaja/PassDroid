# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid android/build/Dockerfile
# (commit c9880b87): image name, Mesa build tools for part 05, nothing else.
#
# Build image for LineageOS 19.1 (Android 12L), BlackBerry Passport.
#
# The host build tools of AOSP 12 (soong/go, ninja, ckati, clang, jdk11) exist only as
# x86_64 Linux prebuilts, so on an Apple Silicon Mac the image must be built and run with
# --platform linux/amd64 (Docker Desktop runs it under Rosetta).
#
#   docker build --platform linux/amd64 -t passport-android-build parts/04-android-tree/build
#
# The source tree (/lineage), the build output (/lineage/out) and ccache (/ccache) are not
# part of the image; run.sh keeps them in named volumes.
FROM --platform=linux/amd64 ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive \
    LANG=C.UTF-8 \
    LC_ALL=C.UTF-8 \
    TZ=UTC

# Packages the LineageOS wiki lists for 19.1 on Ubuntu 20.04, the AOSP list, and tools for
# inspecting images (cpio, dtc). The Passport kernel is not built here (part 01 has its own
# container); this tree only takes its modules.
# No JDK: 12L uses prebuilts/jdk/jdk11 from the source tree.
RUN apt-get update && apt-get install -y --no-install-recommends \
        bc bison build-essential ccache curl flex g++-multilib gcc-multilib \
        git git-lfs gnupg gperf imagemagick \
        lib32ncurses-dev lib32readline-dev lib32z1-dev libc6-dev-i386 \
        libelf-dev lz4 libncurses5 libncurses-dev libsdl1.2-dev libssl-dev \
        libxml2 libxml2-utils lzop rsync schedtool squashfs-tools xsltproc \
        zip unzip zlib1g-dev fontconfig \
        python3 python3-pip python-is-python3 \
        ca-certificates openssh-client wget cpio kmod file patch gawk m4 perl \
        procps psmisc time less nano vim-tiny sudo locales tzdata xz-utils zstd \
        libtinfo5 ninja-build pkg-config device-tree-compiler u-boot-tools \
    && rm -rf /var/lib/apt/lists/*

# The repo launcher as published by Google. The repo tool itself is fetched into .repo/repo
# by `repo init`.
# Part 05 (graphics, milestone M3) builds Mesa 26.2.7 and minigbm with meson through GloDroid's
# aospext. It asks for meson >= 1.4.0, ninja, python3 mako and pyyaml (parts/05-graphics/REPORT.md).
# Ubuntu 20.04 ships meson 0.53, so meson comes from PyPI, pinned. The headless M2 build does not
# use any of these.
RUN python3 -m pip install --no-cache-dir 'meson==1.4.2' 'mako==1.3.5' 'PyYAML==6.0.1' packaging

RUN curl -fsSL https://storage.googleapis.com/git-repo-downloads/repo -o /usr/local/bin/repo \
    && chmod 0755 /usr/local/bin/repo \
    && git lfs install --system

# Build user. An AOSP build is not run as root: some tools refuse, and the volumes would
# end up owned by root.
ARG BUILD_UID=1000
ARG BUILD_GID=1000
RUN groupadd -g ${BUILD_GID} build \
    && useradd -m -u ${BUILD_UID} -g ${BUILD_GID} -s /bin/bash build \
    && echo 'build ALL=(ALL) NOPASSWD:ALL' > /etc/sudoers.d/build \
    && chmod 0440 /etc/sudoers.d/build \
    && mkdir -p /lineage/out /ccache \
    && chown -R build:build /lineage /ccache

# When a named volume is attached for the first time it inherits the ownership (build) of
# these directories.
VOLUME ["/lineage", "/lineage/out", "/ccache"]

USER build
WORKDIR /lineage

# `repo init` insists on a git identity. A generic one is used so that no local commit in
# the source tree refers to a person or a machine.
RUN git config --global user.name "passport build" \
    && git config --global user.email "build@localhost" \
    && git config --global color.ui false \
    && git config --global advice.detachedHead false \
    && git config --global http.postBuffer 524288000 \
    && git config --global --add safe.directory '*'

ENV USE_CCACHE=1 \
    CCACHE_EXEC=/usr/bin/ccache \
    CCACHE_DIR=/ccache \
    CCACHE_COMPRESS=1 \
    CCACHE_MAXSIZE=30G \
    LINEAGE_ROOT=/lineage \
    PATH=/home/build/bin:/usr/local/bin:/usr/local/sbin:/usr/sbin:/usr/bin:/sbin:/bin

CMD ["/bin/bash", "-l"]
