# Historical comparison only. The normal build uses its real clock.
include/generated/utsversion.h: private KBUILD_BUILD_VERSION := 1
include/generated/utsversion.h: private KBUILD_BUILD_TIMESTAMP := Tue Oct 13 22:43:22 CST 2026
usr/initramfs_data.cpio: private KBUILD_BUILD_TIMESTAMP := @1791902460
