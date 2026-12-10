# Android C++ runtime

The supplied APK's ARM64 libraries depend on `libc++_shared.so`, but that APK does not include it. The compatibility host itself does not need this file to compile.

For a local device test, copy the **Android NDK ARM64** shared C++ runtime here as `libc++_shared.so`. In an installed NDK it is normally under:

```text
toolchains/llvm/prebuilt/<host>/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so
```

Use an Android/Bionic library, not the Linux distribution's glibc C++ library. The setup helper copies it unchanged to `lib/` only when the current APK does not supply its own version.

This local dependency is ignored by Git and excluded from the clean development-kit export, alongside its locally supplied notices. Keep the original NDK notices with any separately redistributed NDK files. No game-native library belongs in this directory.
