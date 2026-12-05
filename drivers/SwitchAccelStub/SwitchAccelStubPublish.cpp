// SPDX-License-Identifier: BSD-2-Clause-Patent
// Publishes SwitchAccelStub.cpp's accelerator from bsd_init, long before backboardd starts: load IOGPUFamily (prelinked;
// nothing else loads it) so the IOAcceleratorES metaclass exists, register our subclass (switch_kernel_classes), then
// attach one registered, never-started instance to the platform expert. Same staging as TegraGM20B.cpp's publish() and
// UniXNU-qemu's QemuMetalPublish.cpp. Registering is what IOServiceGetMatchingServices needs (kIOServiceMatchedState,
// IOService::getMatchingServices). Any failure is a build or ABI mismatch, so it panics instead of costing 30 s per boot.
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOService.h>
#include <libkern/OSKextLib.h>
#include <pexpert/pexpert.h>
#include <libkern/c++/OSMetaClass.h>
#include "../../kits/SwitchBoard/SwitchBoardKernel.h"
#if (defined(DEVELOPMENT) && DEVELOPMENT) || (defined(DEBUG) && DEBUG)
#include <IOKit/IOLib.h>
#include <kern/clock.h>
#include <kern/thread_call.h>
#include <libkern/c++/OSIterator.h>
#define SWITCH_ACCEL_STUB_DIAG 1
#endif

extern "C" {
OSReturn switch_kernel_classes(void (*initialize)());
void switch_accel_stub_static_init(void) __asm__("__GLOBAL__sub_I_SwitchAccelStub.cpp");
IOService *switch_accel_stub_allocate(void);
unsigned switch_accel_stub_instance_size(void);
void switch_accel_stub_publish(void);
}

#ifdef SWITCH_ACCEL_STUB_DIAG
// IOService::getMatchingServices, which IOServiceGetMatchingServices reaches too, lists a service only once its
// matching job has run to its end (kIOServiceMatchedState), and registerService only queues that job. A count of 0
// straight after registerService is therefore not a mismatch; these lines say when each state arrives and, if it never
// does, what the registry says about the stub. Nothing here sleeps the boot thread.
static unsigned accelerators_visible(void)
{
    unsigned count = 0;
    OSDictionary *match = IOService::serviceMatching("IOAcceleratorES");
    OSIterator *found = match ? IOService::getMatchingServices(match) : nullptr;
    while (found && found->getNextObject())
        count++;
    OSSafeReleaseNULL(found);
    OSSafeReleaseNULL(match);
    return count;
}

static uint64_t uptime_ms(void)
{
    uint64_t now = 0, ns = 0;
    clock_get_uptime(&now);
    absolutetime_to_nanoseconds(now, &ns);
    return ns / NSEC_PER_MSEC;
}

static IOService *gStub;
static thread_call_t gProbe;
static unsigned gProbes;

// `count` is false inside a notification: counting takes the notification lock, which a handler should not need.
static void log_state(const char *when, bool count)
{
    const IOOptionBits state = gStub->getState();
    IOLog("SwitchAccelStub: %s at %llu ms: state %#x (registered %d matched %d inactive %d), busy %u, visible to matching %d\n",
          when, static_cast<unsigned long long>(uptime_ms()), static_cast<unsigned>(state),
          (state & kIOServiceRegisteredState) != 0, (state & kIOServiceMatchedState) != 0,
          (state & kIOServiceInactiveState) != 0, static_cast<unsigned>(gStub->getBusyState()),
          count ? static_cast<int>(accelerators_visible()) : -1);
}

static bool stub_arrived(void *, void *ref, IOService *service, IONotifier *)
{
    if (service == gStub)
        log_state(static_cast<const char *>(ref), false);
    return true;
}

static void stub_probe(thread_call_param_t, thread_call_param_t)
{
    static const uint32_t seconds[] = {3, 30};
    log_state(gProbes == 0 ? "probe 3 s after registering" : "probe 33 s after registering", true);
    if (++gProbes < sizeof(seconds) / sizeof(seconds[0])) {
        uint64_t deadline = 0;
        clock_interval_to_deadline(seconds[gProbes], NSEC_PER_SEC, &deadline);
        thread_call_enter_delayed(gProbe, deadline);
    }
}

static void watch_stub(IOService *accelerator)
{
    gStub = accelerator;
    gStub->retain();
    OSDictionary *published = IOService::serviceMatching("IOAcceleratorES");
    OSDictionary *matched = IOService::serviceMatching("IOAcceleratorES");
    IOService::addMatchingNotification(gIOPublishNotification, published, &stub_arrived, nullptr,
                                       const_cast<char *>("registered"));
    IOService::addMatchingNotification(gIOMatchedNotification, matched, &stub_arrived, nullptr,
                                       const_cast<char *>("matched"));
    OSSafeReleaseNULL(published);
    OSSafeReleaseNULL(matched);
}

static void start_probes(void)
{
    gProbe = thread_call_allocate(stub_probe, nullptr);
    if (!gProbe)
        return;
    uint64_t deadline = 0;
    clock_interval_to_deadline(3, NSEC_PER_SEC, &deadline);
    thread_call_enter_delayed(gProbe, deadline);
}
#endif

void switch_accel_stub_publish(void)
{
    // When the board has the GPU feature and switch-no-gpu is absent, drivers/TegraGM20B publishes the real AGXAccelerator.
    // The stub would end QuartzCore's poll before that exists and Metal would cache an empty device list for backboardd's
    // lifetime, so it stays out of the way then. A board without the feature never starts that driver, so it needs the stub
    // whatever the boot-args say.
    unsigned noGpu = 0;
    const bool parsed = PE_parse_boot_argn("switch-no-gpu", &noGpu, sizeof(noGpu));
    const bool stubWanted = (parsed && noGpu) || !switch_board_has(SWITCH_FEATURE_GPU);
#ifdef SWITCH_ACCEL_STUB_DIAG
    IOLog("SwitchAccelStub: switch-no-gpu %s value %u, %s\n", parsed ? "found" : "absent", noGpu,
          stubWanted ? "publishing the stub" : "not publishing the stub");
#endif
    if (!stubWanted)
        return;
    const kern_return_t loaded = OSKextLoadKextWithIdentifier("com.apple.iokit.IOGPUFamily");
    if (loaded)
        panic("SwitchAccelStub: IOGPUFamily load failed 0x%x", loaded);
    const OSSymbol *name = OSSymbol::withCString("IOAcceleratorES");
    const OSMetaClass *parent = name ? OSMetaClass::getMetaClassWithName(name) : nullptr;
    OSSafeReleaseNULL(name);
    if (!parent || parent->getClassSize() != 136 || switch_accel_stub_instance_size() != 136) {
        panic("SwitchAccelStub: IOAcceleratorES %p size %u, ours %u", parent, parent ? parent->getClassSize() : 0,
              switch_accel_stub_instance_size());
    }
    const OSReturn registered = switch_kernel_classes(switch_accel_stub_static_init);
    if (registered)
        panic("SwitchAccelStub: registering its class failed: 0x%x", registered);
    IOService *accelerator = switch_accel_stub_allocate();
    if (!accelerator || !accelerator->init())
        panic("SwitchAccelStub: allocation failed");
    if (!accelerator->attach(IOService::getPlatform()))
        panic("SwitchAccelStub: attach to the platform failed");
#ifdef SWITCH_ACCEL_STUB_DIAG
    watch_stub(accelerator);
#endif
    accelerator->registerService();
#ifdef SWITCH_ACCEL_STUB_DIAG
    log_state("registerService returned", true);
    start_probes();
#endif
    accelerator->release();
}
