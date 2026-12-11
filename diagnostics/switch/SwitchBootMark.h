/* The boot progress after arm_vm_init, drawn on the real-device framebuffer trace (SwitchBootTrace.c). Debug kernels only:
 * in release every call is a macro that evaluates nothing. The list is in source call order; a point's cell is its index. */
#ifndef SWITCH_BOOT_MARK_H
#define SWITCH_BOOT_MARK_H

#define SWITCH_BOOT_POINTS(X)                                   \
    X(VM_DONE, "ARM_VM_INIT RETURNED")                          \
    X(SERIAL_INIT, "SERIAL_INIT RETURNED")                      \
    X(KPRINTF, "KPRINTF STARTUP DONE")                          \
    X(CONSOLE, "PE_INIT_PRINTF RETURNED")                       \
    X(PLATFORM_ENTER, "PE_INIT_PLATFORM ENTER")                 \
    X(PLATFORM_DONE, "PE_INIT_PLATFORM RETURNED")               \
    X(MACHINE_STARTUP, "MACHINE_STARTUP ENTER")                 \
    X(BOOTSTRAP, "KERNEL_BOOTSTRAP ENTERED")                    \
    X(BOOTSTRAP_THREAD, "KERNEL_BOOTSTRAP_THREAD ENTERED")      \
    X(IOKIT_ENTER, "PE_INIT_IOKIT ENTER")                       \
    X(IOKIT_DONE, "PE_INIT_IOKIT RETURNED")                     \
    X(BSD_INIT, "BSD_INIT ENTERED")                             \
    X(APFS_LOADED, "APFS KEXT LOADED")                          \
    X(BSD_READY, "IOBSD PUBLISHED")                             \
    X(ROOT_PREPARE, "ROOT BOOT PREPARE ENTERED")                \
    X(SD_START, "SD BLOCK PUBLISH START")                       \
    X(SD_DONE, "SD BLOCK PUBLISH DONE")                         \
    X(BOARD_THREAD, "BOARD DRIVER THREAD RUNNING")              \
    X(FAN_START, "FAN SERVICE START ENTERED")                   \
    X(FAN_COOLING, "COOLING ON: FAN AT THE TOP STEP")           \
    X(TMP451_OK, "FIRST TMP451 READ ACCEPTED")                  \
    X(MOUNT_BEGIN, "VFS_MOUNTROOT BEGIN")                       \
    X(ROOT_MOUNTED, "ROOT MOUNTED")                             \
    X(LAUNCHD_EXEC, "LAUNCHD EXEC")

enum switch_boot_point {
#define SWITCH_BOOT_POINT_ENUM(name, text) SWITCH_BOOT_##name,
    SWITCH_BOOT_POINTS(SWITCH_BOOT_POINT_ENUM)
#undef SWITCH_BOOT_POINT_ENUM
        SWITCH_BOOT_POINT_COUNT
};

#if DEVELOPMENT || DEBUG
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* A point reached, or a point whose step failed (drawn red). Both are no-ops until the trace build attached. */
void switch_boot_mark(enum switch_boot_point point);
void switch_boot_fail(enum switch_boot_point point);
/* The latest finer step, as text: the kernel_bootstrap steps and the board driver being started. */
void switch_boot_note(const char *text);

/* The status strip (kernel/switch/diag/status.c fills it, the fan service and the display driver feed it). The strip is
 * 112 pixel columns of the panel's portrait surface (the bottom of the landscape view), drawn on the loader framebuffer
 * and, once the display driver scans its own surface, copied over the same columns of each frame it shows. */
struct switch_boot_fan {
    uint64_t read_ms; /* uptime of the last accepted reading, 0 before the first */
    uint32_t reads;   /* accepted readings */
    int32_t soc_mc, max_mc;
    uint32_t duty;
    uint32_t started;
};
struct switch_boot_panel_state {
    uint32_t display_owned; /* the display driver scans its own surface */
    uint32_t frames;        /* frames it copied the strip into */
    uint32_t refused;       /* frames where the copy was refused */
};
/* What the display driver counted since boot, from NativeLegacyDisplay.cpp (switch_display_status, weak here: a kernel
 * without the driver has none). Read only: the driver's own members, no register. */
struct switch_boot_display {
    uint64_t frame_ends;
    uint32_t swizzled;  /* CPU frames through swizzle(), where the strip is laid over */
    uint32_t swaps, presents, direct, gpu, bytes, underflows, rejected;
    uint32_t hw_rotate, rotated, double_buffered, direct_on;
    /* The frame end interrupt's reasons (NativeLegacyDisplay's frameEndNeeded, the plain members only): 1 vsync armed, 2 a flip
     * pending, 4 a replaced flip, 8 a copy drawing, 16 a frame held, 32 a kick deferred, 64 a present deferred. 0 with the
     * frame end count flat is an idle compositor; any bit with it flat is a frame waiting for an interrupt. */
    uint32_t frame_end_why;
};
/* NativeLegacyDisplay, when the strip's copy over a frame was refused. */
void switch_boot_panel_refused(void);
/* The fan service, once per tick: `accepted` when the TMP451 reading was taken, its millidegrees, the duty set. */
void switch_boot_fan_report(int accepted, int32_t millicelsius, uint32_t duty, uint64_t uptime_ms);
void switch_boot_fan_get(struct switch_boot_fan *out);
/* The last step switch_boot_note was given, copied into out (NUL ended, cut to size). */
void switch_boot_last_event(char *out, unsigned size);
/* Seven lines of text for the strip: drawn at once, and kept for the display driver's frames. No-ops until the trace build
 * attached. */
void switch_boot_panel_set(const char *const *lines, unsigned count);
/* 0 takes the strip off the display driver's frames (it stays on the loader framebuffer). */
void switch_boot_panel_enable(int on);
void switch_boot_panel_state(struct switch_boot_panel_state *out);
/* SwitchDiag's boot_progress_prepare_scanout (1) and cancel_scanout (0): who scans what. */
void switch_boot_panel_owner(int display_driver);
/* NativeLegacyDisplay, once per frame it copies: the band to lay over the surface, or NULL. */
const uint32_t *switch_boot_panel_band(uint32_t *first_column, uint32_t *columns);
#ifdef __cplusplus
}
#endif
#else
#define switch_boot_mark(point) ((void)sizeof(point))
#define switch_boot_fail(point) ((void)sizeof(point))
#define switch_boot_note(text)  ((void)sizeof(text))
#define switch_boot_fan_report(accepted, millicelsius, duty, uptime_ms) \
    ((void)sizeof((accepted) + (millicelsius) + (duty) + (uptime_ms)))
#define switch_boot_panel_owner(display_driver) ((void)sizeof(display_driver))
#endif

#endif
