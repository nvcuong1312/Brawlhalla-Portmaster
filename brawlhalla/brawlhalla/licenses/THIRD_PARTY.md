# Third-party sources

The vendored compatibility source is the required runtime subset of [portmaster-unity](https://github.com/wild1walker/portmaster-unity), commit `2c02e5b16d94983d487a4ebecb9241661e8ec7c2`. Its MIT licence is retained at `vendor/portmaster-unity/LICENSE` and `portmaster-unity.MIT.txt`.

The loader, Android shims and fake JNI are built from source in this repository. The local pure-BSS ELF loader fix is already present in the vendored source and recorded in `vendor/patches/zero-fill-segment.patch`. `src/air_hybris_compat.c` builds the upstream Android ABI adapters with standard condition-variable waits for AIR. `src/opensles.c` is the upstream SDL audio adapter used by this host. These compatibility changes do not alter the APK or its native libraries.

The libhybris source comes from commit `7079712a42ea2754adf747e70c6cc75764c8596e`. Notices are preserved in its individual files and under `vendor/portmaster-unity/runtime/thirdparty/libhybris/`; licence texts are also included here. Android JNI headers retain their Apache 2.0 notices. Unused upstream helper source may remain in the vendored subset; the build's source list is explicit.

SDL2, EGL, GLES and zlib are linked from the build/system environment. Android C++ runtime files, game APKs, OBBs and extracted game-native libraries are not bundled. The player supplies them separately. This project is not an official Blue Mammoth Games or Ubisoft release.
