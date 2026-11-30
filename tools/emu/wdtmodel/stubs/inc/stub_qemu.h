/* The few QEMU types and calls tegra.wdt and tegra.timer use, on a virtual clock the test steps. */
#ifndef STUB_QEMU_H
#define STUB_QEMU_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define g_assert_not_reached() __builtin_trap()
#define OBJECT_CHECK(type, obj, name) ((type *)(obj))
#define OBJECT(x) ((void *)(x))
#define DEVICE(x) ((DeviceState *)(x))
#define DEVICE_CLASS(x) ((DeviceClass *)(x))
#define SYS_BUS_DEVICE(x) ((SysBusDevice *)(x))
#define TYPE_SYS_BUS_DEVICE "sys-bus-device"
#define DEVICE_NATIVE_ENDIAN 0
#define LOG_GUEST_ERROR 1

typedef uint64_t hwaddr;
typedef struct Error Error;
typedef struct DeviceState { int unused; } DeviceState;
typedef struct SysBusDevice { DeviceState parent; } SysBusDevice;
typedef struct Property { const char *name; size_t offset; uint32_t def; } Property;
typedef struct MemoryRegion MemoryRegion;
typedef struct qemu_irq_s { int level; int raised; int lowered; const char *name; } *qemu_irq;
typedef struct ptimer_state ptimer_state;
typedef int VMStateField;
typedef struct VMStateDescription { const char *name; int version_id, minimum_version_id; VMStateField *fields; } VMStateDescription;
typedef struct ObjectClass { int unused; } ObjectClass;
typedef struct MemoryRegionOps {
    uint64_t (*read)(void *, hwaddr, unsigned);
    void (*write)(void *, hwaddr, uint64_t, unsigned);
    int endianness;
} MemoryRegionOps;
struct MemoryRegion { hwaddr addr; const MemoryRegionOps *ops; void *opaque; };
typedef struct DeviceClass {
    Property *props;
    void (*realize)(DeviceState *, Error **);
    const VMStateDescription *vmsd;
    void (*reset)(DeviceState *);
} DeviceClass;
typedef struct TypeInfo {
    const char *name, *parent;
    size_t instance_size;
    void (*class_init)(ObjectClass *, void *);
} TypeInfo;

#define VMSTATE_PTIMER(a, b) 0
#define VMSTATE_UINT32(a, b) 0
#define VMSTATE_INT32(a, b) 0
#define VMSTATE_BOOL(a, b) 0
#define VMSTATE_END_OF_LIST() 0
#define DEFINE_PROP_UINT32(n, t, f, d) { n, offsetof(t, f), d }
#define DEFINE_PROP_END_OF_LIST() { 0, 0, 0 }

#define PTIMER_POLICY_WRAP_AFTER_ONE_PERIOD 1
#define PTIMER_POLICY_CONTINUOUS_TRIGGER 2
#define PTIMER_POLICY_NO_IMMEDIATE_TRIGGER 4
#define PTIMER_POLICY_NO_IMMEDIATE_RELOAD 8
#define PTIMER_POLICY_NO_COUNTER_ROUND_DOWN 16
#define WATCHDOG_ACTION_RESET 1

ptimer_state *ptimer_init(void (*cb)(void *), void *opaque, int policy);
void ptimer_set_freq(ptimer_state *s, uint32_t freq);
void ptimer_transaction_begin(ptimer_state *s);
void ptimer_transaction_commit(ptimer_state *s);
void ptimer_set_limit(ptimer_state *s, uint64_t limit, int reload);
void ptimer_run(ptimer_state *s, int oneshot);
void ptimer_stop(ptimer_state *s);
uint64_t ptimer_get_count(ptimer_state *s);

void sysbus_init_irq(SysBusDevice *d, qemu_irq *irq);
void sysbus_init_mmio(SysBusDevice *d, MemoryRegion *mr);
void memory_region_init_io(MemoryRegion *mr, void *owner, const MemoryRegionOps *ops, void *opaque, const char *name, uint64_t size);
void device_class_set_legacy_reset(DeviceClass *dc, void (*reset)(DeviceState *));
void device_class_set_props(DeviceClass *dc, Property *props);
void type_register_static(const TypeInfo *info);
#define type_init(fn) static void __attribute__((constructor)) fn##_ctor(void) { fn(); }

void qemu_log_mask(int mask, const char *fmt, ...);
void error_report_err(Error *err);
void qmp_watchdog_set_action(int action, Error **errp);
void watchdog_perform_action(void);
void tegra_pmc_set_rst_status(uint32_t value);
void tegra_cpu_reset_assert(int cpu);
void tegra_cpu_reset_deassert(int cpu, int flow);
void stub_irq_raise(hwaddr addr, qemu_irq irq);
void stub_irq_lower(hwaddr addr, qemu_irq irq);
#define TRACE_IRQ_RAISE(addr, irq) stub_irq_raise(addr, irq)
#define TRACE_IRQ_LOWER(addr, irq) stub_irq_lower(addr, irq)
#define TRACE_READ(a, o, v) ((void)0)
#define TRACE_WRITE(a, o, v, n) ((void)0)
#define TEGRA_WDT0_SIZE 0x20
#endif
