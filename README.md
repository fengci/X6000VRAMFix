# X6000VRAMFix

English · [简体中文](README.zh-CN.md)

An experimental [Lilu](https://github.com/acidanthera/Lilu) plugin for the **Radeon RX 5700 XT on macOS Sequoia (Darwin 24.x, x86_64)**. It changes how the X6000 driver reuses video memory. Test it if `AMD ERROR! Failed to allocate size` occurs repeatedly while the reusable VRAM pool grows and free VRAM falls.

Starting with **1.1.0**, the plugin no longer hardcodes a single driver UUID or fixed offset. It adapts across macOS 15 minor updates by locating `AMDGraphicsAccelerator::populateAccelConfig` dynamically and requiring a unique 19-byte instruction match before clearing the reuse flags.

## Check compatibility

Run these commands on the Mac you plan to test.

```sh
sw_vers -productVersion
sw_vers -buildVersion
uname -mr
kmutil showloaded | grep -E 'as\.vit9696\.Lilu[[:space:]]|RadeonX6000[[:space:]]'
```

| Component | Verified environments |
| --- | --- |
| GPU | Radeon RX 5700 XT 8 GB |
| Systems | macOS 15.8.4 (`24H326`, Darwin `24.6.0`, `x86_64`) and macOS 15.8.6 (`24H5411c`, Darwin `24.6.0`, `x86_64`) |
| AMD driver | `AMDRadeonX6000` 7.0.0 (`C3D8E8A0-796E-3B7A-9E36-05DE1BC26A20` on `24H326`; `78F8A99E-94AD-3BFF-92A6-9630B0C6652F` on `24H5411c`) |
| Bootloader and dependency | OpenCore 1.0.8, Lilu 1.7.3 (declared minimum 1.7.2) |

Other Sequoia minor builds on `x86_64` are supported automatically as long as the target instruction sequence in `AMDRadeonX6000` remains uniquely matched. If a future update changes that code path, the plugin skips patching safely and reports the reason in IORegistry.

## Install

1. Save a full copy of your working EFI and keep a bootable fallback. Use a test EFI for the first boot.
2. In **Releases**, download `X6000VRAMFix-1.1.0-Sequoia.zip` and its `.sha256` file into the same folder. Run the command below in that folder and check for `OK`.

   ```sh
   shasum -a 256 -c X6000VRAMFix-1.1.0-Sequoia.zip.sha256
   ```

3. Extract the ZIP. Copy `X6000VRAMFix.kext` to `EFI/OC/Kexts/`. Keep only one copy of the plugin, including any earlier builds with a different bundle identifier.
4. In your own `EFI/OC/config.plist`, add one entry under `Kernel → Add` **after `Lilu.kext`**. If your editor already added the entry, update it in place.

   | Key | Value |
   | --- | --- |
   | `Arch` | `x86_64` |
   | `BundlePath` | `X6000VRAMFix.kext` |
   | `Comment` | `X6000VRAMFix 1.1.0 (Sequoia)` |
   | `Enabled` | `true` (Boolean) |
   | `ExecutablePath` | `Contents/MacOS/X6000VRAMFix` |
   | `MinKernel` | `24.0.0` |
   | `MaxKernel` | `24.99.99` |
   | `PlistPath` | `Contents/Info.plist` |

5. Validate the configuration with the `ocvalidate` bundled with your OpenCore version. Reboot using the test EFI.

## Verify under load

Run the following before installation and again after reboot while repeating the same window, browser or Metal workload.

```sh
kmutil showloaded | grep -F 'org.x6000vramfix.kext'
ioreg -r -c X6000VRAMFix -d 1 -l | grep -E 'VRAMFix(Active|Mode|Status|Method|Offset)|VersionInfo'
ioreg -r -c AMDRadeonX6000_AMDNavi10GraphicsAccelerator -d 1 -l |
  grep -oE '"(orphanedReusableVidMemoryBytes|vramFreeBytes|recoveryCount)"[[:space:]]*=[[:space:]]*[0-9]+' | sort -u
/usr/bin/log show --last boot --style compact --info \
  --predicate 'process == "kernel" AND eventMessage CONTAINS "Failed to allocate size:"'
```

`kmutil` checks loading, and `ioreg -r -c X6000VRAMFix` reports `VRAMFixActive = Yes`, `VRAMFixStatus = "active"`, `VRAMFixMethod` (`symbol` or `text-scan`), and the matched offset. To check the runtime effect, watch `orphanedReusableVidMemoryBytes` across repeated allocations—it stayed at zero on the test machine. Compare free VRAM, log counts, responsiveness and `recoveryCount` over equal time windows.

## Disable or remove

For a temporary test, add `-amdvramfixoff` to the OpenCore `boot-args` and reboot. To remove the plugin, disable or remove its `Kernel → Add` entry, remove `X6000VRAMFix.kext`, validate and reboot. If startup fails, use your fallback EFI to restore the working configuration.

## Implementation and test scope

The plugin runs in normal boot mode on macOS Sequoia (`Darwin 24.x`, `x86_64`). When `AMDRadeonX6000` loads:

1. It first tries to resolve `AMDRadeonX6000_AMDGraphicsAccelerator::populateAccelConfig(IOAccelConfig*)` via Lilu and searches a bounded `+0x500` byte window for the 19-byte instruction sequence.
2. If symbol lookup is unavailable, it parses the loaded Mach-O header to locate `__TEXT,__text` and scans that section.
3. Patching proceeds **only if the 19-byte sequence matches exactly once**. Zero or multiple matches skip the change safely.
4. On a unique match, Lilu clears the two VRAM reuse flags (`0x30` -> `0x00`) in memory, verifies the byte readback, and publishes status properties to IORegistry via `thread_call`.

The plugin targets the shared driver routine and has no per-card PCI ID filter.

On one RX 5700 XT running `24H326`, the same 252 Metal operations produced 47 allocation error lines before the change and zero after it, with all byte comparisons passing; median encode-to-completion time for repeated fixed-size allocations rose from 12.00 to 12.96 ms. On `24H5411c`, the `1.1.0` adaptive build has been boot-verified on hardware: IORegistry reported `VRAMFixActive = Yes`, `VRAMFixStatus = "active"`, `VRAMFixMethod = "symbol"`, and `VRAMFixOffset = 0x366c`, with `orphanedReusableVidMemoryBytes = 0`, `recoveryCount = 0`, and zero `Failed to allocate size` kernel log lines. The public `1.1.0` binary has byte-identical `__TEXT,__text` machine code to the boot-tested build, differing only in bundle identifier and binary UUID.

## Build from source

Use macOS with Xcode command line tools and the macOS 15.5 SDK. `make` downloads the pinned Lilu sources and checks the archive SHA-256 before extraction. Override `SDK` if the SDK is installed elsewhere.

```sh
make
make test
make package
```

The plugin is in `build/X6000VRAMFix.kext`. The ZIP and checksum are in `dist/`.

The VRAM reuse approach comes from Jan Hiebert's [AMDRadeonVRAMFixup](https://github.com/eytschjey/AMDRadeonVRAMFixup/tree/dcfe97c624a8f588b8ccfd3ad36ed2c872431149). The build uses [Lilu's plugin entry point](https://github.com/acidanthera/Lilu/tree/05001c3997eb2d7f342ebf006068702732710e37). See [third-party notices](THIRD_PARTY_NOTICES.txt).
