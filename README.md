# X6000VRAMFix

English · [简体中文](README.zh-CN.md)

An experimental [Lilu](https://github.com/acidanthera/Lilu) plugin for the **Radeon RX 5700 XT on macOS Sequoia 15.8.4 (24H326)**. It changes how the X6000 driver reuses video memory. Test it if `AMD ERROR! Failed to allocate size` occurs repeatedly while the reusable VRAM pool grows and free VRAM falls.

## Check compatibility

Run these commands on the Mac you plan to test.

```sh
sw_vers -buildVersion
uname -mr
kmutil showloaded | grep -E 'as\.vit9696\.Lilu[[:space:]]|RadeonX6000[[:space:]]'
```

| Component | Tested configuration |
| --- | --- |
| GPU | Radeon RX 5700 XT 8 GB |
| System | macOS 15.8.4, build `24H326`, Darwin `24.6.0`, `x86_64` |
| AMD driver | `AMDRadeonX6000` 7.0.0 |
| Driver UUID | `C3D8E8A0-796E-3B7A-9E36-05DE1BC26A20` |
| Bootloader and dependency | OpenCore 1.0.8, Lilu 1.7.3 (declared minimum 1.7.2) |

Compare the UUID on the **AMD driver** line. This identifies the driver build. The same GPU model can run a different driver after a macOS update. This release targets the configuration above. Other GPUs and builds are untested.

## Install

1. Save a full copy of your working EFI and keep a bootable fallback. Use a test EFI for the first boot.
2. In **Releases**, download `X6000VRAMFix-1.0.0-24H326.zip` and its `.sha256` file into the same folder. Run the command below in that folder and check for `OK`.

   ```sh
   shasum -a 256 -c X6000VRAMFix-1.0.0-24H326.zip.sha256
   ```

3. Extract the ZIP. Copy `X6000VRAMFix.kext` to `EFI/OC/Kexts/`. Keep only one copy of the plugin, including any earlier builds with a different bundle identifier.
4. In your own `EFI/OC/config.plist`, add one entry under `Kernel → Add` **after `Lilu.kext`**. If your editor already added the entry, update it in place.

   | Key | Value |
   | --- | --- |
   | `Arch` | `x86_64` |
   | `BundlePath` | `X6000VRAMFix.kext` |
   | `Comment` | `X6000VRAMFix 1.0.0 (24H326)` |
   | `Enabled` | `true` (Boolean) |
   | `ExecutablePath` | `Contents/MacOS/X6000VRAMFix` |
   | `MinKernel` | `24.6.0` |
   | `MaxKernel` | `24.6.0` |
   | `PlistPath` | `Contents/Info.plist` |

5. Validate the configuration with the `ocvalidate` bundled with your OpenCore version. Reboot using the test EFI.

## Verify under load

Run the following before installation and again after reboot while repeating the same window, browser or Metal workload.

```sh
kmutil showloaded | grep -F 'org.x6000vramfix.kext'
ioreg -r -c AMDRadeonX6000_AMDNavi10GraphicsAccelerator -d 1 -l |
  grep -oE '"(orphanedReusableVidMemoryBytes|vramFreeBytes|recoveryCount)"[[:space:]]*=[[:space:]]*[0-9]+' | sort -u
/usr/bin/log show --last boot --style compact --info \
  --predicate 'process == "kernel" AND eventMessage CONTAINS "Failed to allocate size:"'
```

`kmutil` checks loading. To check the effect, watch `orphanedReusableVidMemoryBytes` across repeated allocations. It stayed at zero on the test machine. Compare free VRAM, log counts, responsiveness and `recoveryCount` over equal time windows. A single failed attempt can trigger a successful retry, and several log lines can belong to one request.

## Disable or remove

For a temporary test, add `-amdvramfixoff` to the OpenCore `boot-args` and reboot. To remove the plugin, disable or remove its `Kernel → Add` entry, remove `X6000VRAMFix.kext`, validate and reboot. If startup fails, use your fallback EFI to restore the working configuration.

## Implementation and test scope

The plugin runs in normal boot mode on Darwin 24.6. It checks the X6000 image bounds, Mach-O header, driver UUID and instruction sequence in `AMDGraphicsAccelerator::populateAccelConfig`. A mismatch skips the change. On a match, Lilu clears two reuse flags in memory. The plugin targets the shared driver routine and has no per-card PCI ID filter.

On one RX 5700 XT, the same 252 Metal operations produced 47 allocation error lines before the change and zero after it. Both runs passed all byte comparisons. Median encode-to-completion time for repeated fixed-size allocations rose from 12.00 to 12.96 ms. Reducing driver reuse can increase allocation work.

The boot test used an earlier local build. The public 1.0.0 binary has identical machine code, with a new bundle identifier and build UUID. Boot testing of this repackaged binary is pending.

## Build from source

Use macOS with Xcode command line tools and the macOS 15.4 SDK. `make` downloads the pinned Lilu sources and checks the archive SHA-256 before extraction. Override `SDK` if the SDK is installed elsewhere.

```sh
make
make package
```

The plugin is in `build/X6000VRAMFix.kext`. The ZIP and checksum are in `dist/`.

The VRAM reuse approach comes from Jan Hiebert's [AMDRadeonVRAMFixup](https://github.com/eytschjey/AMDRadeonVRAMFixup/tree/dcfe97c624a8f588b8ccfd3ad36ed2c872431149). The build uses [Lilu's plugin entry point](https://github.com/acidanthera/Lilu/tree/05001c3997eb2d7f342ebf006068702732710e37). See [third-party notices](THIRD_PARTY_NOTICES.txt).
