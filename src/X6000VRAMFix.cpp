// Based on the Radeon VRAM reuse setting identified by Jan Hiebert
// in AMDRadeonVRAMFixup (BSD-3-Clause).
// Target: macOS Sequoia (Darwin 24.x), x86_64.
// Locates populateAccelConfig via symbol or unique __TEXT,__text pattern match
// so macOS 15.x minor updates work without hardcoding kext UUIDs or offsets.
#include <Headers/plugin_start.hpp>
#include <Headers/kern_api.hpp>
#include <Headers/kern_patcher.hpp>
#include <Headers/kern_version.hpp>
#include <IOKit/IOService.h>
#include <kern/thread_call.h>
#include "PatchScanner.hpp"

static const char *disableArgs[] {"-amdvramfixoff", "-x"};
static const char *driverPaths[] {
    "/System/Library/Extensions/AMDRadeonX6000.kext/Contents/MacOS/AMDRadeonX6000"
};
static KernelPatcher::KextInfo driver {
    "com.apple.kext.AMDRadeonX6000", driverPaths, arrsize(driverPaths),
    {}, {}, KernelPatcher::KextInfo::Unloaded
};

static constexpr const char *populateSymbol =
    "__ZN37AMDRadeonX6000_AMDGraphicsAccelerator19populateAccelConfigEP13IOAccelConfig";
static constexpr size_t symbolScanWindow = 0x500;

static constexpr uint8_t context[] {
    0x8b, 0x4b, 0x08,                    // mov 8(%rbx), %ecx
    0x81, 0xc9, 0x00, 0x42, 0x80, 0x30,  // or $0x30804200, %ecx
    0x89, 0x4b, 0x08,                    // mov %ecx, 8(%rbx)
    0xc7, 0x43, 0x64, 0x4b, 0, 0, 0      // movl $0x4b, 0x64(%rbx)
};
static constexpr size_t flagByte = 8;
static_assert(context[flagByte] == 0x30, "unexpected reuse flags");

namespace Status {
static bool active = false;
static const char *state = "waiting";
static const char *method = "none";
static uint32_t patchOffset = 0;
static IOService *service = nullptr;
static thread_call_t publishCall = nullptr;

static void publish(thread_call_param_t, thread_call_param_t) {
    auto instance = __atomic_load_n(&service, __ATOMIC_ACQUIRE);
    if (instance) {
        instance->setProperty("VRAMFixActive", __atomic_load_n(&active, __ATOMIC_ACQUIRE));
        instance->setProperty("VRAMFixMode", "Sequoia-auto");
        instance->setProperty("VRAMFixStatus", __atomic_load_n(&state, __ATOMIC_ACQUIRE));
        instance->setProperty("VRAMFixMethod", __atomic_load_n(&method, __ATOMIC_ACQUIRE));
        instance->setProperty("VRAMFixOffset", __atomic_load_n(&patchOffset, __ATOMIC_RELAXED), 32);
    }
}

static void schedulePublish() {
    auto call = __atomic_load_n(&publishCall, __ATOMIC_ACQUIRE);
    if (call)
        thread_call_enter(call);
}

static void update(bool isActive, const char *newState, const char *newMethod, uint32_t offset) {
    __atomic_store_n(&patchOffset, offset, __ATOMIC_RELAXED);
    __atomic_store_n(&method, newMethod, __ATOMIC_RELEASE);
    __atomic_store_n(&state, newState, __ATOMIC_RELEASE);
    __atomic_store_n(&active, isActive, __ATOMIC_RELEASE);
    schedulePublish();
}
} // namespace Status

class EXPORT X6000VRAMFix : public IOService {
    OSDeclareDefaultStructors(X6000VRAMFix)
public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
};

OSDefineMetaClassAndStructors(X6000VRAMFix, IOService)

IOService *X6000VRAMFix::probe(IOService *provider, SInt32 *score) {
    return ADDPR(startSuccess) ? IOService::probe(provider, score) : nullptr;
}

bool X6000VRAMFix::start(IOService *provider) {
    if (!IOService::start(provider)) {
        SYSLOG("vram", "failed to start parent IOService");
        return false;
    }
    setProperty("VersionInfo", kextVersion);
    setProperty("VRAMFixMode", "Sequoia-auto");
    auto call = thread_call_allocate(Status::publish, nullptr);
    if (call) {
        retain();
        __atomic_store_n(&Status::service, static_cast<IOService *>(this), __ATOMIC_RELEASE);
        __atomic_store_n(&Status::publishCall, call, __ATOMIC_RELEASE);
        Status::schedulePublish();
    }
    registerService();
    return true;
}

static void processDriver(void *, KernelPatcher &patcher, size_t index,
                          mach_vm_address_t address, size_t size) {
    if (index == KernelPatcher::KextInfo::Unloaded || index != driver.loadIndex)
        return;

    if (!address || size < sizeof(mach_header_64) + sizeof(context)) {
        Status::update(false, "skipped-invalid-image", "none", 0);
        SYSLOG("vram", "skipped: invalid X6000 image size");
        return;
    }

    auto *base = reinterpret_cast<uint8_t *>(address);
    size_t matchOffset = 0;
    const char *usedMethod = nullptr;
    unsigned found = 0;

    // Strategy 1: resolve populateAccelConfig symbol and search within a bounded window.
    auto funcAddr = patcher.solveSymbol(index, populateSymbol);
    patcher.clearError();
    if (funcAddr >= address && funcAddr < address + size) {
        const size_t funcRel = static_cast<size_t>(funcAddr - address);
        const size_t remaining = size - funcRel;
        const size_t window = remaining < symbolScanWindow ? remaining : symbolScanWindow;
        size_t rel = 0;
        found = PatchScanner::findUniquePattern(base + funcRel, window, context, sizeof(context), rel);
        if (found == 1) {
            matchOffset = funcRel + rel;
            usedMethod = "symbol";
        } else if (found > 1) {
            Status::update(false, "skipped-ambiguous-symbol-window", "symbol", 0);
            SYSLOG("vram", "skipped: ambiguous pattern inside populateAccelConfig");
            return;
        }
    }

    // Strategy 2: parse __TEXT,__text from the loaded Mach-O header and require a unique match.
    if (!usedMethod) {
        size_t textOff = 0, textSize = 0;
        if (!PatchScanner::findTextSection(base, size, textOff, textSize)) {
            Status::update(false, "skipped-invalid-macho", "none", 0);
            SYSLOG("vram", "skipped: failed to parse X6000 __TEXT,__text");
            return;
        }
        size_t rel = 0;
        found = PatchScanner::findUniquePattern(base + textOff, textSize, context, sizeof(context), rel);
        if (found == 1) {
            matchOffset = textOff + rel;
            usedMethod = "text-scan";
        } else if (found == 0) {
            Status::update(false, "skipped-pattern-not-found", "text-scan", 0);
            SYSLOG("vram", "skipped: populateAccelConfig pattern not found");
            return;
        } else {
            Status::update(false, "skipped-pattern-ambiguous", "text-scan", 0);
            SYSLOG("vram", "skipped: populateAccelConfig pattern matched multiple sites");
            return;
        }
    }

    auto *instructions = base + matchOffset;
    if (memcmp(instructions, context, sizeof(context)) != 0) {
        Status::update(false, "skipped-recheck-failed", usedMethod, 0);
        return;
    }

    // Restrict the lookup to one candidate. Lilu uses a strict upper bound.
    static constexpr uint8_t replacement = 0;
    KernelPatcher::LookupPatch patch {&driver, context + flagByte, &replacement, 1, 1};
    auto *target = instructions + flagByte;
    patcher.clearError();
    patcher.applyLookupPatch(&patch, target, 2);
    if (patcher.getError() != KernelPatcher::Error::NoError || *target != replacement) {
        Status::update(false, "failed-apply-patch", usedMethod, static_cast<uint32_t>(matchOffset));
        SYSLOG("vram", "X6000 patch verification failed, error %d", patcher.getError());
        patcher.clearError();
        return;
    }

    Status::update(true, "active", usedMethod, static_cast<uint32_t>(matchOffset));
    SYSLOG("vram", "X6000 Sequoia VRAM reuse flags cleared via %s at +0x%zx", usedMethod, matchOffset);
}

static void pluginStart() {
    if (getKernelVersion() != KernelVersion::Sequoia) {
        Status::update(false, "skipped-non-sequoia", "none", 0);
        return;
    }
    auto result = lilu.onKextLoad(&driver, 1, processDriver, nullptr);
    if (result != LiluAPI::Error::NoError) {
        Status::update(false, "failed-register-callback", "none", 0);
        SYSLOG("vram", "X6000 callback registration failed, error %d", result);
    }
}

PluginConfiguration ADDPR(config) {
    xStringify(PRODUCT_NAME), parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::AllowNormal, disableArgs, arrsize(disableArgs),
    nullptr, 0, nullptr, 0, KernelVersion::Sequoia, KernelVersion::Sequoia, pluginStart
};
