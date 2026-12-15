// Based on the Radeon VRAM reuse setting identified by Jan Hiebert
// in AMDRadeonVRAMFixup (BSD-3-Clause). Target: Sequoia 24H326, x86_64.
#include <Headers/plugin_start.hpp>
#include <Headers/kern_api.hpp>
#include <Headers/kern_patcher.hpp>
#include <mach-o/loader.h>

static const char *disableArgs[] {"-amdvramfixoff", "-x"};
static const char *driverPaths[] {
    "/System/Library/Extensions/AMDRadeonX6000.kext/Contents/MacOS/AMDRadeonX6000"
};
static KernelPatcher::KextInfo driver {
    "com.apple.kext.AMDRadeonX6000", driverPaths, arrsize(driverPaths),
    {}, {}, KernelPatcher::KextInfo::Unloaded
};

// Offsets from this driver's Mach header, independently of the KC slide.
// The kext has LC_UUID at 0x658. The instruction is at
// AMDGraphicsAccelerator::populateAccelConfig (0x345e) + 0x261.
static constexpr size_t uuidOffset = 0x658;
static constexpr uint8_t expectedUUID[] {
    0xc3, 0xd8, 0xe8, 0xa0, 0x79, 0x6e, 0x3b, 0x7a,
    0x9e, 0x36, 0x05, 0xde, 0x1b, 0xc2, 0x6a, 0x20
};
static constexpr size_t contextOffset = 0x345e + 0x261 - 3;
static constexpr uint8_t context[] {
    0x8b, 0x4b, 0x08,                    // mov 8(%rbx), %ecx
    0x81, 0xc9, 0x00, 0x42, 0x80, 0x30,  // or $0x30804200, %ecx
    0x89, 0x4b, 0x08,                    // mov %ecx, 8(%rbx)
    0xc7, 0x43, 0x64, 0x4b, 0, 0, 0
};
static constexpr size_t flagByte = 8;
static_assert(context[flagByte] == 0x30, "unexpected reuse flags");

static void processDriver(void *, KernelPatcher &patcher, size_t index,
                          mach_vm_address_t address, size_t size) {
    if (index == KernelPatcher::KextInfo::Unloaded || index != driver.loadIndex)
        return;

    if (!address || size < contextOffset + sizeof(context)) {
        SYSLOG("vram", "skipped: invalid X6000 image size");
        return;
    }
    auto *base = reinterpret_cast<uint8_t *>(address);
    auto *header = reinterpret_cast<const mach_header_64 *>(base);
    auto *uuid = reinterpret_cast<const uuid_command *>(base + uuidOffset);
    if (header->magic != MH_MAGIC_64 || uuid->cmd != LC_UUID ||
        uuid->cmdsize != sizeof(uuid_command) ||
        memcmp(uuid->uuid, expectedUUID, sizeof(expectedUUID))) {
        SYSLOG("vram", "skipped: X6000 UUID or header changed");
        return;
    }
    auto *instructions = base + contextOffset;
    if (memcmp(instructions, context, sizeof(context))) {
        SYSLOG("vram", "skipped: populateAccelConfig mismatch");
        return;
    }

    // Restrict the lookup to one candidate. Lilu uses a strict upper bound.
    static constexpr uint8_t replacement = 0;
    KernelPatcher::LookupPatch patch {&driver, context + flagByte, &replacement, 1, 1};
    auto *target = instructions + flagByte;
    patcher.applyLookupPatch(&patch, target, 2);
    if (patcher.getError() != KernelPatcher::Error::NoError || *target != replacement) {
        SYSLOG("vram", "X6000 patch verification failed, error %d", patcher.getError());
        patcher.clearError();
        return;
    }
    SYSLOG("vram", "X6000 24H326 VRAM reuse flags cleared and verified");
}

static void pluginStart() {
    if (getKernelVersion() != KernelVersion::Sequoia || getKernelMinorVersion() != 6)
        return;
    auto result = lilu.onKextLoad(&driver, 1, processDriver, nullptr);
    if (result != LiluAPI::Error::NoError)
        SYSLOG("vram", "X6000 callback registration failed, error %d", result);
}

PluginConfiguration ADDPR(config) {
    xStringify(PRODUCT_NAME), parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::AllowNormal, disableArgs, arrsize(disableArgs),
    nullptr, 0, nullptr, 0, KernelVersion::Sequoia, KernelVersion::Sequoia, pluginStart
};
