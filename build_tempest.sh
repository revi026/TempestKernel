#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 revi026 (Tempest kernel)
# build_tempest.sh : builds the kernel Tempest for the Galaxy J7 Prime (on7xelte): Image and the device trees.
#   TOOLCHAIN=/path/to/aarch64-linux-android-4.9 ./build_tempest.sh
# TOOLCHAIN  GCC 4.9 of Android 9:  git clone --depth 1 -b android-9.0.0_r1 \
#            https://android.googlesource.com/platform/prebuilts/gcc/linux-x86/aarch64/aarch64-linux-android-4.9
# OUT        output folder (default: ../tempest-out)      JOBS  parallel jobs (default: all processors)
# On the PC: x86_64 Linux with bash, make, gcc, perl, python3, bc and unshare (util-linux).
# The build sees itself in /mnt/tempest (a mount namespace of its own), so the kernel holds no path of the PC. With the same
# source, compiler, KBUILD_BUILD_TIMESTAMP and KBUILD_BUILD_VERSION only a few build times differ (.github/README.md).
set -euo pipefail
S=$(cd "$(dirname "$0")" && pwd); O=${OUT:-$S/../tempest-out}; T=${TOOLCHAIN:-}
[ -x "$T/bin/real-aarch64-linux-android-gcc" ] || { sed -n 4,10p "$0"; echo "STOP: TOOLCHAIN does not point to that compiler" >&2; exit 1; }
[ ! -e "$S/.config" ] || { echo "STOP: there is a .config in the source folder; run: make ARCH=arm64 mrproper" >&2; exit 1; }
mkdir -p "$O"; O=$(cd "$O" && pwd); T=$(cd "$T" && pwd); export S O T JOBS=${JOBS:-$(nproc)} KBUILD_BUILD_USER=${KBUILD_BUILD_USER:-$(id -un)} KBUILD_BUILD_HOST=${KBUILD_BUILD_HOST:-tempest}
unshare -rm bash -c 'set -e; mount -t tmpfs t /mnt; mkdir -p /mnt/tempest/{src,out,gcc,bin}; mount --bind "$S" /mnt/tempest/src; mount --bind "$O" /mnt/tempest/out; mount --bind "$T" /mnt/tempest/gcc
for f in /mnt/tempest/gcc/bin/aarch64-linux-android-*; do ln -s "$f" /mnt/tempest/bin/; done; ln -sf /mnt/tempest/gcc/bin/real-aarch64-linux-android-gcc /mnt/tempest/bin/aarch64-linux-android-gcc
cd /mnt/tempest/src; export ARCH=arm64 CROSS_COMPILE=/mnt/tempest/bin/aarch64-linux-android- ANDROID_MAJOR_VERSION=r LOCALVERSION=
M=(make O=/mnt/tempest/out HOSTCFLAGS="-Wall -std=gnu89 -fcommon -O1" HOSTCXXFLAGS="-fcommon -O1")
"${M[@]}" tempest_on7xelte_defconfig; "${M[@]}" -j"$JOBS" Image
for r in 00 01 02; do "${M[@]}" exynos7870-on7xelte_swa_open_$r.dtb; done'
B=$O/arch/arm64/boot; python3 "$S/tempest/mkdt.py" "$O/dt.img" "$B"/dts/exynos7870-on7xelte_swa_open_0{0,1,2}.dtb
ls -l "$B/Image" "$O/dt.img"; sha256sum "$B/Image" "$O/dt.img"
