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
#ifdef __cplusplus
extern "C" {
#endif
/* A point reached, or a point whose step failed (drawn red). Both are no-ops until the trace build attached. */
void switch_boot_mark(enum switch_boot_point point);
void switch_boot_fail(enum switch_boot_point point);
/* The latest finer step, as text: the kernel_bootstrap steps and the board driver being started. */
void switch_boot_note(const char *text);
#ifdef __cplusplus
}
#endif
#else
#define switch_boot_mark(point) ((void)sizeof(point))
#define switch_boot_fail(point) ((void)sizeof(point))
#define switch_boot_note(text)  ((void)sizeof(text))
#endif

#endif
