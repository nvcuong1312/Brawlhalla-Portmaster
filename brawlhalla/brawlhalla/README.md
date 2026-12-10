# Brawlhalla development kit

This is an unfinished ARM64 Android AIR compatibility host. The loading screen renders, but menu/gameplay have not been verified. It is not ready for a PortMaster release.

## Install development files

Copy `Brawlhalla.sh` and its neighboring `brawlhalla/` folder together to your firmware's ports directory. The launcher uses PortMaster's normal control-folder discovery and `get_controls`; it is not tied to a muOS path.

Add your unmodified Android APK as `brawlhalla/base.apk`. Add matching expansion files to `brawlhalla/data/obb/`, keeping their original `main.<version>.<package>.obb` or `patch.<version>.<package>.obb` filenames. The client supplies the expected versions and sizes; the port has no APK hash allowlist. An updated APK may require updated OBB data or further bridge work.

The setup helper extracts the APK's assets and ARM64 native libraries on first launch and when the APK changes. No modified APK is generated. The supplied APK needs an additional Android C++ runtime; see [runtime/README.md](runtime/README.md).

This host requires Linux ARM64, working SDL2/EGL/GLES libraries, Python 3, system CA certificates, and permission to mount the game's FAT32 OBB images read-only with loop/vfat support. Google Play services and automatic Google Play OBB downloading are unavailable.

## Development run limits

The launcher currently runs a bounded 180-second startup test. It stops the game if available host RAM falls below 96 MiB or process swap exceeds 384 MiB, with a 1.5 GiB process address-space limit. These conservative defaults cannot establish full-game compatibility on the 1 GiB test device.

For an independently configured test environment, developers can set `BRAWLHALLA_TEST_SECONDS` (1–3600), `BRAWLHALLA_RLIMIT_KB`, `BRAWLHALLA_MIN_AVAILABLE_KB` and `BRAWLHALLA_MAX_SWAP_KB` before launching. `AIR_MEMORY_INCLUDE_SWAP=1` and `AIR_RUNTIME_MEMORY_INCLUDE_SWAP=1` opt into reporting actual active swap as part of the guest's backed memory budget. They do not create RAM or swap. This setup has not yet produced a verified playable client.

The scripts never create/enable swap, alter kernel VM settings or install a boot service. Zram is refused in this development configuration because it caused a kernel fault on the TrimUI test firmware. Keep device-specific experiments outside the sharing kit.

Hold Select + Start for at least 750 ms to request exit. This shortcut is implemented but not yet physically verified. During a long native loading/GC callback it may be delayed; the external guard still enforces the test limits.

## Logs and controls

`setup-log.txt` records APK preparation, `log.txt` records runtime output, and `dev/guard.log` records a guard stop. These files and generated `assets/`, `lib/`, `cache/`, `data/` and `conf/` are local player/development files.

Input is delivered through the SDL controller bridge using the PortMaster controller mapping. Actual button behavior, audible sound and gameplay still require testing.

## Compile

Build the compatibility host from the repository root with `tools/build.ps1 -BuildImage`, or `bash tools/build-native.sh` on ARM64 Linux. The build installs `brawlhalla_host64` here. Neither the APK nor OBB is needed to compile. See the repository README for the complete build and export commands.

The kit export excludes player files and does not create a ZIP. PortMaster submission metadata and artwork have not yet been prepared.
