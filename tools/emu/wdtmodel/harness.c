/* tegra.wdt and tegra.timer from the QEMU tree, compiled against stubs with a virtual clock. The ptimer stub follows
 * QEMU's: a transaction commit reloads from the limit when one was set, a tick reloads a periodic timer. */
#include <stdarg.h>
#include <stdlib.h>

#include "tegra_common.h"

#include "wdt.c"
#include "timer.c"

tegra_timer *tegra_timer_devs[14];
tegra_wdt *tegra_wdt_devs[5];

struct ptimer_state {
    void (*cb)(void *);
    void *opaque;
    uint64_t period_ns, limit, delta, next_event;
    int enabled, policy;
    bool need_reload;
};

static uint64_t now_ns;
static ptimer_state *timers[32];
static int timer_count;
static const TypeInfo *types[4];
static DeviceClass current_class;
static double first_irq = -1, first_fiq = -1, reset_at = -1, cpu_reset = -1;
static int irq_raises, irq_lowers;

ptimer_state *ptimer_init(void (*cb)(void *), void *opaque, int policy)
{
    ptimer_state *s = calloc(1, sizeof(*s));
    s->cb = cb, s->opaque = opaque, s->policy = policy;
    timers[timer_count++] = s;
    return s;
}
void ptimer_set_freq(ptimer_state *s, uint32_t freq) { s->period_ns = 1000000000ull / freq; }
void ptimer_transaction_begin(ptimer_state *s) { (void)s; }
static void reload(ptimer_state *s)
{
    if (s->delta == 0 && !(s->policy & PTIMER_POLICY_NO_IMMEDIATE_RELOAD)) s->delta = s->limit;
    if (s->delta == 0 || s->period_ns == 0) { s->enabled = 0; return; }
    if (s->enabled) s->next_event = now_ns + s->delta * s->period_ns;
}
void ptimer_transaction_commit(ptimer_state *s)
{
    if (s->need_reload) { reload(s); s->need_reload = false; }
}
void ptimer_set_limit(ptimer_state *s, uint64_t limit, int rl)
{
    s->limit = limit;
    if (rl) s->delta = limit;
    s->need_reload = true;
}
void ptimer_run(ptimer_state *s, int oneshot)
{
    bool was_disabled = !s->enabled;
    s->enabled = oneshot ? 2 : 1;
    if (was_disabled) s->need_reload = true;
}
uint64_t ptimer_get_count(ptimer_state *s)
{
    if (!s->enabled) return s->delta;
    return (s->next_event - now_ns + s->period_ns - 1) / s->period_ns;
}
void ptimer_stop(ptimer_state *s)
{
    if (!s->enabled) return;
    s->delta = ptimer_get_count(s);
    s->enabled = 0;
    s->need_reload = false;
}
static void tick(ptimer_state *s)
{
    if (s->enabled == 2) { s->delta = 0; s->enabled = 0; }
    else { s->delta = s->limit; reload(s); }
    s->cb(s->opaque);
    ptimer_transaction_commit(s);
}

void sysbus_init_irq(SysBusDevice *d, qemu_irq *irq) { (void)d; *irq = calloc(1, sizeof(**irq)); }
void sysbus_init_mmio(SysBusDevice *d, MemoryRegion *mr) { (void)d; (void)mr; }
void memory_region_init_io(MemoryRegion *mr, void *owner, const MemoryRegionOps *ops, void *opaque, const char *name, uint64_t size)
{ (void)owner; (void)name; (void)size; mr->ops = ops, mr->opaque = opaque; }
void device_class_set_legacy_reset(DeviceClass *dc, void (*reset)(DeviceState *)) { dc->reset = reset; }
void device_class_set_props(DeviceClass *dc, Property *props) { dc->props = props; }
void type_register_static(const TypeInfo *info) { for (int i = 0; i < 4; i++) if (!types[i]) { types[i] = info; return; } }
void qemu_log_mask(int mask, const char *fmt, ...) { (void)mask; (void)fmt; }
void error_report_err(Error *err) { (void)err; }
void qmp_watchdog_set_action(int action, Error **errp) { (void)action; (void)errp; }
void watchdog_perform_action(void) { if (reset_at < 0) reset_at = now_ns / 1e9; }
void tegra_pmc_set_rst_status(uint32_t v) { (void)v; }
void tegra_cpu_reset_assert(int cpu) { (void)cpu; if (cpu_reset < 0) cpu_reset = now_ns / 1e9; }
void tegra_cpu_reset_deassert(int cpu, int flow) { (void)cpu; (void)flow; }
void stub_irq_raise(hwaddr addr, qemu_irq irq) { (void)addr; irq->level = 1; irq_raises++; if (irq->name && irq->name[0] == 'i' && first_irq < 0) first_irq = now_ns / 1e9; if (irq->name && irq->name[0] == 'f' && first_fiq < 0) first_fiq = now_ns / 1e9; }
void stub_irq_lower(hwaddr addr, qemu_irq irq) { (void)addr; irq->level = 0; irq_lowers++; }

static void *make(const char *name, uint32_t id, uint32_t freq)
{
    const TypeInfo *info = NULL;
    for (int i = 0; i < 4; i++) if (types[i] && !strcmp(types[i]->name, name)) info = types[i];
    DeviceClass *dc = &current_class;
    memset(dc, 0, sizeof(*dc));
    info->class_init((ObjectClass *)dc, NULL);
    void *dev = calloc(1, info->instance_size);
    for (Property *p = dc->props; p && p->name; p++) {
        uint32_t v = p->def;
        if (!strcmp(p->name, "id")) v = id;
        if (!strcmp(p->name, "freq") && freq) v = freq;
        *(uint32_t *)((char *)dev + p->offset) = v;
    }
    dc->realize(dev, NULL);
    dc->reset(dev);
    return dev;
}

static void run_until(double seconds)
{
    uint64_t end = (uint64_t)(seconds * 1e9);
    for (;;) {
        ptimer_state *next = NULL;
        for (int i = 0; i < timer_count; i++)
            if (timers[i]->enabled && (!next || timers[i]->next_event < next->next_event)) next = timers[i];
        if (!next || next->next_event > end) { now_ns = end; return; }
        if (next->next_event > now_ns) now_ns = next->next_event;
        tick(next);
        if (reset_at >= 0) return;
    }
}

static tegra_wdt *wdt;
static tegra_timer *tmr;
static void wdt_w(unsigned off, uint32_t v) { tegra_wdt_priv_write(wdt, off, v, 4); }
static void tmr_w(unsigned off, uint32_t v) { tegra_timer_priv_write(tmr, off, v, 4); }

static void setup(uint32_t source, uint32_t tmr_freq)
{
    memset(timers, 0, sizeof(timers)); timer_count = 0;
    now_ns = 0; first_irq = first_fiq = reset_at = cpu_reset = -1; irq_raises = irq_lowers = 0;
    wdt = make("tegra.wdt", 0, 0);
    tmr = make("tegra.timer", source, tmr_freq);
    wdt->irq->name = "irq"; wdt->fiq->name = "fiq";
    memset(tegra_timer_devs, 0, sizeof(tegra_timer_devs)); memset(tegra_wdt_devs, 0, sizeof(tegra_wdt_devs));
    tegra_timer_devs[source] = tmr; tegra_wdt_devs[4] = wdt;
}

/* The heartbeat's sequence (kernel/switch/diag/heartbeat.c, heartbeat.h): TMR6 250 ms periodic, period 48, interrupt and
 * PMC2CAR reset, START as the beat. */
static void heartbeat_arm(void)
{
    wdt_w(0xc, 0xc45a); wdt_w(0x8, 2);
    tmr_w(0, (1u << 31) | (1u << 30) | 249999u);
    wdt_w(0x0, 6u | (48u << 4) | (1u << 12) | (1u << 15));
    wdt_w(0x8, 1);
}

static void report(const char *name)
{
    printf("%s irq=%.4f fiq=%.4f reset=%.4f irq_level=%d\n", name, first_irq, first_fiq, reset_at, wdt->irq->level);
}

static void linux_like_arm(void)
{
    wdt_w(0xc, 0xc45a); wdt_w(0x8, 2);
    tmr_w(0, (1u << 31) | (1u << 30) | (5000000u - 1));
    wdt_w(0x0, 5u | (1u << 4) | (1u << 14));
    wdt_w(0x8, 1);
}

static void t4a1_arm(void)
{
    tmr_w(0, 0xc003d090u);
    wdt_w(0x0, 0x00000785u);
    wdt_w(0x8, 1);
}

static void t4a1_stop(void)
{
    wdt_w(0xc, 0xc45a); wdt_w(0x8, 2);
    tmr_w(0, 0);
}

static void beats(int every, int until)
{
    for (int t = every; t <= until && reset_at < 0; t += every) { run_until(t); wdt_w(0x8, 1); }
}

int main(void)
{
    setup(6, 0);
    heartbeat_arm();
    run_until(100);
    report("heartbeat_no_beat");

    setup(6, 0);
    heartbeat_arm();
    beats(4, 120);
    run_until(120);
    report("heartbeat_beats_4s");

    /* The timer runs before START, so START lands between two of its expiries. */
    setup(6, 0);
    wdt_w(0xc, 0xc45a); wdt_w(0x8, 2);
    tmr_w(0, (1u << 31) | (1u << 30) | 249999u);
    wdt_w(0x0, 6u | (48u << 4) | (1u << 12) | (1u << 15));
    run_until(0.1);
    wdt_w(0x8, 1);
    run_until(100);
    printf("heartbeat_phase irq_after_start=%.4f reset_after_start=%.4f\n", first_irq - 0.1, reset_at - 0.1);

    setup(6, 0);
    heartbeat_arm();
    run_until(13);
    int level_before = wdt->irq->level;
    wdt_w(0x8, 1);
    printf("heartbeat_start_clears_irq level_before=%d level_after=%d\n", level_before, wdt->irq->level);
    beats(4, 120);
    run_until(120);
    printf("heartbeat_start_clears_irq reset=%.4f\n", reset_at);

    /* Linux tegra_wdt.c: timer 5 at a quarter of the timeout, PERIOD 1, system reset, 20 s. */
    setup(5, 0);
    linux_like_arm();
    run_until(100);
    report("linux_like_no_beat");

    setup(5, 0);
    linux_like_arm();
    beats(10, 120);
    run_until(120);
    report("linux_like_beats_10s");

    /* T4-A1 (boot/diag/loader/t4a1.h): timer 5 at 250000 us periodic, CONFIG 0x785 (period 120, bits 12 to 15 clear), START;
     * the stop is UNLOCK, DISABLE, PTV 0. The model, not the console, says nothing fires with no action bit. */
    setup(5, 0);
    t4a1_arm();
    run_until(0.5);
    t4a1_stop();
    run_until(200);
    report("t4a1_stopped");
    printf("t4a1_stopped enabled=%d\n", wdt->status.enabled);

    setup(5, 0);
    t4a1_arm();
    run_until(200);
    report("t4a1_left_armed");

    /* DISABLE without the unlock word is ignored by the model, as Linux's driver needs the unlock first. */
    setup(5, 0);
    t4a1_arm();
    run_until(0.5);
    wdt_w(0x8, 2);
    printf("t4a1_disable_without_unlock enabled=%d\n", wdt->status.enabled);
    wdt_w(0xc, 0xc45a); wdt_w(0x8, 2);
    printf("t4a1_disable_with_unlock enabled=%d\n", wdt->status.enabled);

    /* Release: the heartbeat's reset enabled word, disarmed the same way before its first expiry and after the interrupt. */
    setup(6, 0);
    heartbeat_arm();
    run_until(5);
    t4a1_stop();
    run_until(200);
    report("heartbeat_released_early");

    setup(6, 0);
    heartbeat_arm();
    run_until(13);
    t4a1_stop();
    run_until(200);
    report("heartbeat_released_after_irq");

    /* The interrupt stays asserted after a bare disable; START first clears it (heartbeat.h's stop order). */
    setup(6, 0);
    heartbeat_arm();
    run_until(13);
    wdt_w(0x8, 1);
    t4a1_stop();
    run_until(200);
    report("heartbeat_released_start_first");

    setup(6, 0);
    heartbeat_arm();
    run_until(40);
    t4a1_stop();
    run_until(200);
    report("heartbeat_released_after_three_expiries");

    /* A timer no watchdog uses: periodic 100 ms, the interrupt cleared by PCR each time. */
    setup(1, 0);
    tmr_w(0, (1u << 31) | (1u << 30) | 99999u);
    for (int i = 1; i <= 10; i++) { run_until(i * 0.1 + 0.001); tmr_w(4, 1u << 30); }
    printf("plain_timer raises=%d level=%d\n", irq_raises, tmr->irq_sts);
    return 0;
}
