# Replay the build metadata of the historical Mosaico image without changing source.
include/generated/utsversion.h: private KBUILD_BUILD_VERSION := 24
include/generated/utsversion.h: private KBUILD_BUILD_TIMESTAMP := Wed Nov 25 20:42:18 CST 2026
usr/initramfs_data.cpio: private KBUILD_BUILD_TIMESTAMP := @1792938087
