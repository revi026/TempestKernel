# Tempest kernel for the Samsung Galaxy J7 Prime

Linux 3.18.140 for the SM-G610F (`on7xelte`, Exynos 7870). It is the kernel inside the ROM "ColorOS 15 for the Galaxy J7 Prime" by revi026.

**Based on [Revival-kernel](https://github.com/Andeveloperlab/Revival-kernel) by Andeveloperlab**, branch `r30p0-stable`, commit `75ba39a0`. Everything after that commit is the work on Tempest.

| | |
|---|---|
| Version | v1.0 build 5, tag `tempest-v1.0-build5`: the source of the kernel in ColorOS 15 v1.0 beta |
| Name on the phone | `3.18.140-Tempest-v1.0` |
| Tried on | one SM-G610F. SM-G610M and SM-G610Y: not tried |
| Status | beta. Calls and SMS work on that phone with one operator. Emergency calls were never tried |

It is made for that ROM. Do not flash it on Samsung's stock firmware.

## What is different from Revival
- **BPF for Android 15 and later:** ring buffer, socket storage, mmapable arrays, BTF load, more helpers, atomics in the verifier and the arm64 JIT, socket contexts, tracepoint programs.
- **System calls and memory:** `close_range`, `MADV_WIPEONFORK`, reading capabilities newer than this kernel.
- **SELinux and cgroups:** policies with netlink extended permissions, the cgroup layout that current `init` expects.
- **Frozen apps can be killed:** Android freezes apps in the background. Before, a frozen app that was killed kept its memory, and `/data` stayed busy at every shutdown.
- **Apps with a check against debuggers:** `PTRACE_TRACEME` is refused as the policy says, also in permissive mode. Before, such apps could hang for good.
- **Deep sleep:** the touch driver no longer starts the sensor on wake-up while the panel is dark. Before, that ended in a watchdog reset, so the phone had to be kept awake.
- **exFAT:** the sdFAT driver also answers to the name `exfat`, so Android 15 mounts exFAT cards.
- **Battery:** charge limit through `batt_full_capacity`.
- **Clocks:** CPU up to 1794 MHz and GPU up to 1146 MHz. The kernel starts with 1586 and 1001 MHz and goes higher only after the system has asked for it.
- **KernelSU:** interface 7. Only the official manager is accepted (v3.3.2 tried).
- **WireGuard** is switched on.
- **Safety net:** a watchdog service, and a third start in a row that never finishes goes to recovery.

## Good to know
- The program loaders for BPF (`bpfloader`, `netbpfload`, `uprobestatsbpfl`) and `netd` are told that the kernel is 5.10.239, because Android refuses older ones (`kernel/sys.c`). Everything else sees 3.18.140.
- The built-in command line sets SELinux to permissive. `setenforce 1` does not protect the phone either: as in the Revival source, `avc_denied()` in `security/selinux/avc.c` lets ordinary denials through when enforcing. Do not count on SELinux with this kernel.
- 1794 and 1146 MHz are above Samsung's settings. A chip may not take them.

## Build
On x86_64 Linux with bash, make, gcc, perl, python3, bc and unshare:

```bash
git clone --depth 1 -b android-9.0.0_r1 https://android.googlesource.com/platform/prebuilts/gcc/linux-x86/aarch64/aarch64-linux-android-4.9 gcc-4.9
TOOLCHAIN=$PWD/gcc-4.9 ./build_tempest.sh
```

The configuration is `arch/arm64/configs/tempest_on7xelte_defconfig`. The result is `Image` and `dt.img` in `../tempest-out`.

To compare with the published kernel, check out the tag and set before the build:

```bash
export KBUILD_BUILD_USER=revi026 KBUILD_BUILD_VERSION=5 KBUILD_BUILD_TIMESTAMP="Thu Dec 31 10:17:11 +07 2026"
```

Checked on 2026-12-31 with a fresh clone: `dt.img` is the same byte for byte. `Image` has the same size and differs in 34 of 18,193,176 bytes, all of them build times (one line in the Wi-Fi driver, the dates in the built-in empty initramfs) and the build ID computed from them.

### Boot image
The boot image is `Image`, `dt.img` and a ramdisk (the first stage `init` of a LineageOS 20 build). Take the ramdisk from the boot image of the ROM:

```bash
python3 tempest/bootimg.py unpack boot.img parts
python3 tempest/bootimg.py repack parts --kernel ../tempest-out/arch/arm64/boot/Image --dt ../tempest-out/dt.img --out new-boot.img
```

### `CONFIG_TEMPEST_DEBUG`
Off in every published kernel. It is for a developer's own phone and needs a file with your own adb keys, `drivers/kernelsu/kernel/runtime/tempest_rescue_rc.h`, which is not part of this repository.

## Credits
- **Andeveloperlab**: [Revival-kernel](https://github.com/Andeveloperlab/Revival-kernel)
- **furbanoramos21-testing**: [the repository Revival was forked from](https://github.com/furbanoramos21-testing/android_kernel_samsung_exynos7870)
- **samsungexynos7870**: [the Exynos 7870 kernel tree](https://github.com/samsungexynos7870/android_kernel_samsung_exynos7870) at the start of these forks
- **boloaimer**: HeroGrace kernel, Mali r30p0 driver
- **tiann** and the KernelSU developers, **rifsxd**: KernelSU, KernelSU-Next
- **Jason A. Donenfeld**: WireGuard
- **Samsung**: kernel source of the Exynos 7870 phones
- **revi026**: Tempest

## Licence and credit
GPL-2.0 only, see [COPYING](../COPYING). KernelSU: its kernel part has its own notice in `drivers/kernelsu/kernel/LICENSE`.

You may use, change and publish this kernel. If you publish it, or a kernel made from it, the licence requires you to:
- keep [NOTICE](../NOTICE) and every copyright notice in the source, those of revi026 and of all the authors before;
- say which files you changed, and when;
- publish your complete source under the same licence, together with the kernel.

Please also write in your post or release page: **"Based on Tempest by revi026"**, with a link to this repository, and name Revival-kernel by Andeveloperlab. On XDA, credits are a forum rule (12.1).
