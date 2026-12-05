/* The root boot, in every kernel config (kernel/switch/boot/bsd_init.c, once IOBSD exists): the SD card's block device,
 * the NVRAM controller and the board drivers' thread. */
#include <stdint.h>
#include <kern/debug.h>
#include <kern/kern_types.h>
#include <kern/misc_protos.h>
#include "../../kits/SwitchBoard/SwitchBoardKernel.h"
#include "SwitchDiag.h"

extern int switch_block_publish(void);
extern kern_return_t kernel_thread_start(thread_continue_t continuation, void *parameter, thread_t *new_thread);
extern void thread_deallocate(thread_t thread);
extern void thread_terminate_self(void);
extern int tegra_gpio_start(void);
extern int switch_thermal_start(void);
extern int switch_erista_fan_start(void);
extern void switch_erista_fan_arm_start_cap(void);
extern int switch_battery_start(void);
extern int switch_touch_start(void);
extern int switch_buttons_start(void);
extern int switch_motion_start(void);
extern int
switch_sensors_start(void);        /* thermalmonitord's HID temperature sensors, after SwitchThermal/SwitchBattery */
extern int switch_als_start(void); /* after SwitchTouch, which powers the sensor (LDO6) */
extern int switch_bluetooth_start(void); /* no-op with switch-no-bt; runs its bring-up on its own thread */
extern int switch_joycon_start(void);
extern int switch_wlan_publish(void);   /* no-op with switch-no-wlan; runs its bring-up on its own thread */
extern int tegra_mc_errors_start(void); /* the memory controller's error interrupt, before its clients start */
extern int tegra_gm20b_probe(void);     /* no-op with switch-no-gpu; runs its bring-up on its own thread */
extern int tegra_nvdec_probe(void);     /* no-op with switch-no-nvdec; own thread, starts host1x itself */
extern int tegra_nvenc_probe(void);     /* on with NVDEC (switch-no-nvdec turns both off); own thread */
extern int tegra_vic_probe(void);       /* on by default; own thread, waits for NVDEC's bring-up to end */
extern int tegra_nvjpg_probe(void);     /* on by default; own thread, waits for NVDEC's bring-up to end */
extern int
switch_audio_publish(void); /* null sink with switch-no-audio; the Tegra backend sleeps on I2C1, PZ4 and the GIC */
extern int switch_suspend_start(void); /* after every board driver it suspends */
extern int switch_usb_start(void); /* no-op without the ADT's /arm-io/usb-device; runs its bring-up on its own thread */
extern int switch_watchdog_publish(void); /* the IOWatchdog launchd starts watchdogd for (NativeSwitchWatchdog) */
extern int tegra_se_start(void);          /* SE2: known answers, kernel PRNG reseed, a timing run later; own thread */

/* A driver outside the board's feature mask is never started: its init is what touches the chip, so the check has to come
 * before it. Only the watchdog runs on every board: it drives no hardware in a release kernel. */
static void switch_board_driver(unsigned feature, int (*start)(void), const char *name)
{
    if (feature && !switch_board_has((enum switch_feature)feature))
        return;
    switch_boot_note(name);
    if (start())
        printf("Switch: %s did not start\n", name);
}

/* Board drivers (GPIO, fan/thermal, battery) sleep on I2C transfers and wait for the GIC, so they
 * start on their own thread: the root mount never waits behind them. A driver whose interrupt is missing panics with
 * its own reason. The order is the dependency order: Bluetooth first (it publishes the per-unit BD address before anything
 * can sleep), the MC error interrupt ahead of every DMA client, the watchdog before launchd reads its LaunchEvents, SE2
 * early (its thread reseeds the kernel PRNG), Joy-Con after Bluetooth (rail pairing hands them the BD address), sensors
 * right after their sources (thermalmonitord rebuilds a partial list only every 20 s). */
static void switch_board_thread(void *parameter __unused, wait_result_t result __unused)
{
    switch_boot_mark(SWITCH_BOOT_BOARD_THREAD);
    static const struct {
        unsigned feature; /* 0: runs on every board */
        int (*start)(void);
        const char *name;
    } drivers[] = {
        {SWITCH_FEATURE_WIRELESS, switch_bluetooth_start, "SwitchBluetooth"},
        {SWITCH_FEATURE_MC_ERRORS, tegra_mc_errors_start, "the MC error interrupt"},
        {0, switch_watchdog_publish, "NativeSwitchWatchdog"},
        {SWITCH_FEATURE_SE2, tegra_se_start, "TegraSE"},
        {SWITCH_FEATURE_WIRELESS, switch_joycon_start, "SwitchJoyCon"},
        {SWITCH_FEATURE_USB, switch_usb_start, "SwitchUSB"},
        {SWITCH_FEATURE_BUTTONS, tegra_gpio_start, "TegraGPIO"},
        {SWITCH_FEATURE_THERMAL, switch_thermal_start, "SwitchThermal"},
        {SWITCH_FEATURE_ERISTA_FAN, switch_erista_fan_start, "SwitchEristaFan"},
        {SWITCH_FEATURE_CHARGER, switch_battery_start, "SwitchBattery"},
        {SWITCH_FEATURE_SENSORS, switch_sensors_start, "SwitchSensors"},
        {SWITCH_FEATURE_TOUCH, switch_touch_start, "SwitchTouch"},
        {SWITCH_FEATURE_BUTTONS, switch_buttons_start, "SwitchButtons"},
        {SWITCH_FEATURE_ALS, switch_als_start, "SwitchALS"},
        {SWITCH_FEATURE_MOTION, switch_motion_start, "SwitchMotion"},
        {SWITCH_FEATURE_WIRELESS, switch_wlan_publish, "Wi-Fi driver"},
        {SWITCH_FEATURE_GPU, tegra_gm20b_probe, "TegraGM20B"},
        {SWITCH_FEATURE_VIDEO, tegra_nvdec_probe, "TegraNVDEC"},
        {SWITCH_FEATURE_VIDEO, tegra_nvenc_probe, "TegraNVENC"},
        {SWITCH_FEATURE_VIDEO, tegra_vic_probe, "TegraVIC"},
        {SWITCH_FEATURE_VIDEO, tegra_nvjpg_probe, "TegraNVJPG"},
        {SWITCH_FEATURE_AUDIO, switch_audio_publish, "SwitchAudio"},
    };
    for (size_t i = 0; i < sizeof(drivers) / sizeof(drivers[0]); i++)
        switch_board_driver(drivers[i].feature, drivers[i].start, drivers[i].name);
    if (switch_board_has(SWITCH_FEATURE_SLEEP))
        (void)switch_suspend_start();
    thread_terminate_self();
}

static void switch_board_start(void)
{
    thread_t thread = NULL;
    if (kernel_thread_start(switch_board_thread, NULL, &thread) != KERN_SUCCESS)
        panic("Switch: cannot start the board driver thread");
    thread_deallocate(thread);
}

void switch_root_boot_prepare(void)
{
    switch_boot_mark(SWITCH_BOOT_ROOT_PREPARE);
    switch_root_record_begin();
    /* A board whose fan service cannot start must not run on unwatched: this panics if no duty is set in time. */
    if (switch_board_has(SWITCH_FEATURE_ERISTA_FAN))
        switch_erista_fan_arm_start_cap();
    /* The SD block driver owns the controller and finds the APFS partition;
     * IOKit and APFS publish the container and volumes from there. */
    switch_boot_mark(SWITCH_BOOT_SD_START);
    int error = switch_block_publish();
    if (error) {
        switch_boot_fail(SWITCH_BOOT_SD_DONE);
        panic("Switch: SD block device publish failed (%d); see SwitchSD lines above", error);
    }
    switch_boot_mark(SWITCH_BOOT_SD_DONE);
    /* NVRAM controller: IODTNVRAM gains a backend and the "IONVRAM" resource is
     * published (AppleImage4's NVRAM writes wait on it forever). It keeps the
     * NVRAM in RAM until Data is mounted, then in /private/var/Switch/nvram.bin. */
    extern int switch_nvram_publish(void);
    if (switch_nvram_publish())
        printf("Switch: NVRAM controller not registered\n");
    switch_board_start();
    switch_root_record_stage(5);
}
