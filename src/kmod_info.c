#include <mach/mach_types.h>
#include <mach/kmod.h>

extern kern_return_t _start(kmod_info_t *, void *);
extern kern_return_t _stop(kmod_info_t *, void *);
extern kern_return_t X6000VRAMFix_kern_start(kmod_info_t *, void *);
extern kern_return_t X6000VRAMFix_kern_stop(kmod_info_t *, void *);

#define EXPORTED __attribute__((visibility("default")))
EXPORTED KMOD_EXPLICIT_DECL(org.x6000vramfix.kext, "1.1.0", _start, _stop)
EXPORTED kmod_start_func_t *_realmain = X6000VRAMFix_kern_start;
EXPORTED kmod_stop_func_t *_antimain = X6000VRAMFix_kern_stop;
EXPORTED int _kext_apple_cc = __APPLE_CC__;
