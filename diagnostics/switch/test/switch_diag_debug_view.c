// SwitchDiag.h as a debug kernel's XNU includes it: every hook is a function, so the debug units are linked and called.
#include "diagnostics/switch/SwitchDiag.h"

#include "diagnostics/switch/test/switch_diag_debug_view.h"

#if defined(switch_diag_user_syscall) || defined(switch_diag_stage) || defined(switch_diag_process_event) ||         \
    defined(switch_diag_console_active) || defined(switch_diag_console_putc) || defined(switch_root_event) ||        \
    defined(switch_root_data_ownership) || defined(switch_root_record_begin) || defined(switch_root_record_stage) || \
    defined(switch_diag_panic) || defined(switch_diag_init) || defined(switch_root_boot_prepare)
#error "a debug kernel's diagnostic hooks are functions"
#endif

_Static_assert(__builtin_types_compatible_p(__typeof__(switch_diag_user_syscall),
                                            void(unsigned, int, int, uint64_t, uint64_t, int)),
               "the per-syscall observer");
_Static_assert(__builtin_types_compatible_p(__typeof__(switch_diag_stage), void(const char *)), "the stage line");
_Static_assert(__builtin_types_compatible_p(__typeof__(switch_root_event), void(unsigned, int, uint64_t)),
               "the root record");
_Static_assert(__builtin_types_compatible_p(__typeof__(switch_boot_mark), void(enum switch_boot_point)),
               "the post VM marks");
_Static_assert(__builtin_types_compatible_p(__typeof__(switch_boot_note), void(const char *)), "the post VM step line");
_Static_assert(__builtin_types_compatible_p(__typeof__(switch_boot_fan_report), void(int, int32_t, uint32_t, uint64_t)),
               "the fan service's report");
_Static_assert(__builtin_types_compatible_p(__typeof__(switch_boot_panel_owner), void(int)), "who scans the screen");
_Static_assert(__builtin_types_compatible_p(__typeof__(switch_boot_panel_band),
                                            const uint32_t *(uint32_t *, uint32_t *)),
               "the status strip the display driver copies");
_Static_assert(__builtin_types_compatible_p(__typeof__(switch_boot_panel_refused), void(void)),
               "the display driver's refused copy");
_Static_assert(sizeof(struct switch_boot_display) >= sizeof(uint64_t) + 12 * sizeof(uint32_t),
               "what the display driver counted");

int switch_diag_debug_view_hooks(void)
{
    return 1;
}
