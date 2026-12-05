// SPDX-License-Identifier: BSD-2-Clause-Patent
// The Erista's fan and SoC temperature watch (SWITCH_FEATURE_ERISTA_FAN). The OLED's SwitchThermal also moves the CPU on the
// DFLL and the CPU rail; none of that is here. This service only reads the TMP451's SoC diode and sets the fan duty.
//
// Timeline. Before this starts (kernel entry to the board thread) nothing watches the temperature and the fan is as hekate
// left it. start() logs the uptime it ran at. Then: the fan rail and pad are brought up with MMIO only (SwitchEristaFan.h's
// plan, each write checked against its list), the duty goes to the top step, and only then does the first I2C read happen.
// The duty never goes under the floor, so a hung kernel leaves a running fan. Every doubt (a failed read, a stale or
// implausible reading, a sensor still in shutdown) keeps the top step; three bad reads in a row, or a reading at the stop
// limit, set the top step and panic with the cause, which ends the run through the panic path.
// A thread call armed before the SD block device is published panics if this service has not set its first duty within
// SWITCH_ERISTA_FAN_START_CAP_S: a boot that cannot start the fan does not run on.
// The tachometer, ALERT and SOC_THERM are not used: a timer re-reads the sensor every SWITCH_ERISTA_FAN_PERIOD_MS.
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <kern/clock.h>
#include <kern/thread_call.h>
#include <libkern/c++/OSNumber.h>
#include <os/log.h>
#include "../TegraI2C/TegraI2C.h"
#include "../../kits/SwitchCAR/SwitchPMC.h"
#include "../../kits/SwitchFan/SwitchEristaFan.h"
#include "../../kits/SwitchMMIO/SwitchMMIOKernel.h"
#include "../../diagnostics/switch/SwitchBootMark.h"
#include "SwitchPower.h"

namespace {
constexpr unsigned kBus = 1;
constexpr uint8_t kSensor = 0x4c;
constexpr uint8_t kTexasInstruments = 0x55;

struct Page {
    uint32_t base;
    volatile uint8_t *map;
    uint32_t size;
};
}  // namespace

// NOLINTNEXTLINE(misc-use-internal-linkage): OSDefineMetaClassAndStructors needs the class's external linkage
class SwitchEristaFan : public IOService {
    // NOLINTNEXTLINE(misc-explicit-constructor): IOKit's structors macro declares the metaclass constructor
    OSDeclareDefaultStructors(SwitchEristaFan) IOWorkLoop *loop = nullptr;
    IOTimerEventSource *timer = nullptr;
    Page pages[5] = {{0x60006000, nullptr, 0x1000}, {0x6000d000, nullptr, 0x1000}, {0x70003000, nullptr, 0x1000},
                     {0x7000a000, nullptr, 0x100}, {0x7000e000, nullptr, 0x1000}};
    struct switch_fan_control control {};
    uint32_t duty = 0;
    bool sensorRunning = false;
    bool sawReading = false;
    uint64_t startMs = 0;

    static void timerFired(OSObject *owner, IOTimerEventSource *sender);
    uint32_t read(uint32_t address);
    bool write(uint32_t address, uint32_t value);
    bool bringUpRail();
    void setDuty(uint32_t value);
    bool readByte(uint8_t reg, uint8_t *value);
    bool startSensor();
    void tick();
    void giveUp(const char *why, int32_t millicelsius) __dead2;
    uint64_t nowMs() const;

public:
    bool start(IOService *provider) override;
    void free() override;
};

OSDefineMetaClassAndStructors(SwitchEristaFan, IOService)

static SwitchEristaFan *gFan;
static bool gFanRunning;
static thread_call_t gStartCap;

uint64_t SwitchEristaFan::nowMs() const
{
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns / 1000000u;
}

uint32_t SwitchEristaFan::read(uint32_t address)
{
    if (!switch_efan_may_read(address))
        panic("SwitchEristaFan: read of %#x is not on the list", address);
    for (const Page &page : pages)
        if (page.map && address >= page.base && address - page.base < page.size)
            return switch_mmio_read32(page.map, address - page.base);
    panic("SwitchEristaFan: read of %#x is on no mapped page", address);
}

bool SwitchEristaFan::write(uint32_t address, uint32_t value)
{
    if (!switch_efan_may_write(address, value)) {
        IOLog("SwitchEristaFan: write %#x to %#x refused: not on the list\n", value, address);
        return false;
    }
    for (const Page &page : pages) {
        if (page.map && address >= page.base && address - page.base < page.size) {
            switch_mmio_write32(page.map, address - page.base, value);
            (void)switch_mmio_read32(page.map, address - page.base);
            return true;
        }
    }
    return false;
}

bool SwitchEristaFan::bringUpRail()
{
    struct switch_efan_state state = {
        read(SWITCH_EFAN_CAR_RST_L),    read(SWITCH_EFAN_CAR_CLK_ENB_L), read(SWITCH_EFAN_PWM_CSR_1),
        read(SWITCH_EFAN_LCD_GPIO2),    read(SWITCH_EFAN_SATA_LED),      read(SWITCH_EFAN_VBUS_EN0),
        read(SWITCH_EFAN_GPIO_A_CNF),   read(SWITCH_EFAN_GPIO_A_OE),     read(SWITCH_EFAN_GPIO_A_OUT),
        read(SWITCH_EFAN_GPIO_CC_CNF),  read(SWITCH_EFAN_GPIO_CC_OE),    read(SWITCH_EFAN_GPIO_CC_OUT),
        read(SWITCH_EFAN_GPIO_V_CNF),   read(SWITCH_EFAN_PMC_NO_IOPOWER), read(SWITCH_EFAN_PMC_PWR_DET),
    };
    struct switch_efan_step steps[SWITCH_EFAN_MAX_STEPS];
    const int count = switch_efan_plan(&state, steps);
    if (count < 0) {
        IOLog("SwitchEristaFan: the PWM block is not running (CLK_OUT_ENB_L %#x, RST_DEVICES_L %#x): no fan control\n",
              state.clk_enb_l, state.rst_l);
        return false;
    }
    for (int i = 0; i < count; ++i) {
        const struct switch_efan_step &step = steps[i];
        if (step.kind == SWITCH_EFAN_PMC_CLEAR) {
            if (!switch_efan_may_pmc_clear(step.address, step.value))
                return false;
            switch_pmc_rmw(step.address - SWITCH_EFAN_PMC_BASE, step.value, 0);
        } else if (!write(step.address, step.value)) {
            return false;
        }
    }
    IOLog("SwitchEristaFan: fan rail brought up with %d write(s) (PWM_CSR_1 was %#x, LCD_GPIO2 %#x, GPIO A out %#x)\n", count,
          state.pwm_csr, state.lcd_gpio2, state.a_out);
    return true;
}

void SwitchEristaFan::setDuty(uint32_t value)
{
    if (value == duty)
        return;
    if (write(SWITCH_EFAN_PWM_CSR_1, switch_fan_pwm_word(value)))
        duty = value;
}

bool SwitchEristaFan::readByte(uint8_t reg, uint8_t *value)
{
    if (!switch_efan_may_i2c_read(reg))
        panic("SwitchEristaFan: TMP451 read of %#x is not on the list", reg);
    return tegra_i2c_read(kBus, kSensor, reg, value, 1) == 0;
}

// The boot chain's hekate leaves the sensor in shutdown (configuration 0xC0): configuration 0x80 runs it.
bool SwitchEristaFan::startSensor()
{
    uint8_t id = 0;
    uint8_t config = 0;
    if (tegra_i2c_init(kBus) != 0 || !readByte(0xfe, &id) || id != kTexasInstruments || !readByte(0x03, &config)) {
        IOLog("SwitchEristaFan: TMP451 not found on I2C1 (id %#x)\n", id);
        return false;
    }
    if (config & SWITCH_EFAN_TMP451_SHUTDOWN_BIT) {
        const uint8_t run = SWITCH_EFAN_TMP451_CONFIG_RUN;
        if (!switch_efan_may_i2c_write(SWITCH_EFAN_TMP451_CONFIG_WRITE, run) ||
            tegra_i2c_write(kBus, kSensor, SWITCH_EFAN_TMP451_CONFIG_WRITE, &run, 1))
            return false;
    }
    IOLog("SwitchEristaFan: TMP451 configuration was %#x\n", config);
    return true;
}

void SwitchEristaFan::giveUp(const char *why, int32_t millicelsius)
{
    setDuty(SWITCH_ERISTA_FAN_SAFE_DUTY);
    panic("SwitchEristaFan: %s (SoC %d.%03d C, limit %d C, fan at the top step)", why, millicelsius / 1000,
          millicelsius % 1000, SWITCH_ERISTA_FAN_STOP_MILLICELSIUS / 1000);
}

void SwitchEristaFan::tick()
{
    const uint64_t now = nowMs() - startMs;
    uint8_t status = 0, config = 0, high = 0, low = 0;
    bool accepted = false;
    if (!sensorRunning)
        sensorRunning = startSensor();
    if (sensorRunning && readByte(0x02, &status) && readByte(0x03, &config) && readByte(0x01, &high) &&
        readByte(0x10, &low)) {
        accepted = switch_fan_control_feed(&control, static_cast<uint32_t>(now), high, low, status, config);
        if (accepted && !sawReading) {
            sawReading = true;
            switch_boot_mark(SWITCH_BOOT_TMP451_OK);
        }
    } else {
        switch_fan_control_fail(&control);
    }
    const struct switch_fan_decision decision = switch_fan_control_decide(&control, static_cast<uint32_t>(now));
    const uint32_t before = duty;
    setDuty(switch_efan_duty(&decision));
    switch_boot_fan_report(accepted, control.last_good.millicelsius, duty, nowMs());
#if DEVELOPMENT || DEBUG
    if (duty != before) {
        IOLog("SwitchEristaFan: duty %u -> %u at %llu s uptime, SoC %d.%03d C (%s)\n", before, duty, nowMs() / 1000,
              control.last_good.millicelsius / 1000, control.last_good.millicelsius % 1000,
              control.last_good.valid ? "last good reading" : "no reading yet");
    }
#else
    (void)before;
#endif
    if (decision.action == SWITCH_FAN_STOP_REQUEST)
        giveUp(control.bad_streak >= control.limits.max_bad_reads ? "the TMP451 cannot be read" : "SoC at the stop limit",
               control.last_good.millicelsius);
    if (OSNumber *number = OSNumber::withNumber(duty, 32)) {
        setProperty("FanDrive", number);
        number->release();
    }
}

void SwitchEristaFan::timerFired(OSObject *owner, IOTimerEventSource *sender)
{
    auto *self = OSDynamicCast(SwitchEristaFan, owner);
    if (!self)
        return;
    self->tick();
    sender->setTimeoutMS(SWITCH_ERISTA_FAN_PERIOD_MS);
}

bool SwitchEristaFan::start(IOService *provider)
{
    if (!IOService::start(provider))
        return false;
    for (Page &page : pages) {
        page.map = switch_mmio_map(page.base, page.size);
        if (!page.map) {
            IOLog("SwitchEristaFan: register mapping failed\n");
            return false;
        }
    }
    switch_boot_mark(SWITCH_BOOT_FAN_START);
    startMs = nowMs();
    IOLog("SwitchEristaFan: starting at %llu ms of uptime; nothing watched the temperature before this\n", startMs);
    const struct switch_fan_control_limits limits = switch_efan_limits();
    switch_fan_control_init(&control, &limits);
    if (!bringUpRail()) {
        switch_boot_fail(SWITCH_BOOT_FAN_COOLING);
        return false;
    }
    setDuty(SWITCH_ERISTA_FAN_SAFE_DUTY);
    if (duty == SWITCH_ERISTA_FAN_SAFE_DUTY)
        switch_boot_mark(SWITCH_BOOT_FAN_COOLING);
    else
        switch_boot_fail(SWITCH_BOOT_FAN_COOLING);
    __atomic_store_n(&gFanRunning, true, __ATOMIC_RELEASE);
    loop = IOWorkLoop::workLoop();
    timer = loop ? IOTimerEventSource::timerEventSource(this, &SwitchEristaFan::timerFired) : nullptr;
    if (!timer || loop->addEventSource(timer) != kIOReturnSuccess) {
        IOLog("SwitchEristaFan: work loop setup failed, fan left at the top step\n");
        return false;
    }
    setName("SwitchEristaFan");
    registerService();
    timer->setTimeoutMS(1);
    return true;
}

void SwitchEristaFan::free()
{
    if (timer) {
        timer->cancelTimeout();
        if (loop)
            loop->removeEventSource(timer);
        timer->release();
    }
    OSSafeReleaseNULL(loop);
    IOService::free();
}

static void startCapExpired(thread_call_param_t, thread_call_param_t)
{
    if (!__atomic_load_n(&gFanRunning, __ATOMIC_ACQUIRE))
        panic("SwitchEristaFan: no fan control %u s after root boot began; nothing watched the temperature", SWITCH_ERISTA_FAN_START_CAP_S);
}

extern "C" void switch_erista_fan_arm_start_cap(void)
{
    gStartCap = thread_call_allocate(startCapExpired, nullptr);
    if (!gStartCap)
        panic("SwitchEristaFan: no thread call for the start cap");
    uint64_t deadline = 0;
    clock_interval_to_deadline(SWITCH_ERISTA_FAN_START_CAP_S, NSEC_PER_SEC, &deadline);
    thread_call_enter_delayed(gStartCap, deadline);
}

extern "C" int switch_erista_fan_start(void)
{
    if (gFan)
        return 0;
    IOService *resources = IOService::getResourceService();
    SwitchEristaFan *candidate = OSTypeAlloc(SwitchEristaFan);
    if (!resources || !candidate || !candidate->init() || !candidate->attach(resources)) {
        IOLog("SwitchEristaFan: attach failed\n");
        OSSafeReleaseNULL(candidate);
        return -1;
    }
    if (!candidate->start(resources)) {
        candidate->detach(resources);
        candidate->release();
        return -1;
    }
    gFan = candidate;
    return 0;
}
