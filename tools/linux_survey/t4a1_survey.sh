#!/bin/bash
# Read-only survey of the Switchroot Linux for the T4-A1 review. Writes only into the output directory.
# Never opens /dev/mem, /dev/watchdog or any i2c device, never writes to /sys or /proc, never binds or unbinds a driver.
set -u
out="${1:-$HOME/t4a1-survey}"
mkdir -p "$out"
run() { local name="$1"; shift; { echo "# $*"; "$@"; } >"$out/$name.txt" 2>&1 || true; }

run uname uname -a
run cmdline cat /proc/cmdline
run os-release cat /etc/os-release
run iomem cat /proc/iomem
run interrupts cat /proc/interrupts
run watchdog-class ls -l /sys/class/watchdog/
run watchdog-drivers ls -l /sys/bus/platform/drivers/
run clocksource cat /sys/devices/system/clocksource/clocksource0/available_clocksource /sys/devices/system/clocksource/clocksource0/current_clocksource
run dmesg-timers sh -c "dmesg | grep -i -E 'arch_timer|tegra.*timer|clocksource|wdt|watchdog|last reset|reset reason|max77620|pmic'"
run dmesg-full dmesg
run config sh -c "zcat /proc/config.gz | grep -i -E 'WATCHDOG|WDT|TEGRA.*TIMER|ARM_ARCH_TIMER|CLKSRC|MAX77620|SOFT_PLATFORM'"
run modules lsmod
run clk-summary sh -c "grep -i -E 'timer|tmr|wdt|tegra_timer|clk_m|osc' /sys/kernel/debug/clk/clk_summary"
cat /sys/firmware/fdt >"$out/live.dtb" 2>/dev/null || true
if command -v dtc >/dev/null 2>&1 && [ -s "$out/live.dtb" ]; then
    dtc -I dtb -O dts "$out/live.dtb" >"$out/live.dts" 2>"$out/dtc.err" || true
fi
for node in /proc/device-tree/watchdog@60005100 /proc/device-tree/timer@60005000 /proc/device-tree/pmc@7000e400; do
    n="$(echo "$node" | tr '/@' '__')"
    run "node$n" sh -c "ls -l '$node'; for f in '$node'/*; do echo \"== \$f\"; od -An -tx1 \"\$f\" | head -8; done"
done
run timer-nodes sh -c "ls -d /proc/device-tree/*timer* /proc/device-tree/*watchdog* /proc/device-tree/*wdt* 2>&1"
run mmio-claims sh -c "grep -i -E '6000[45]|7000e4|timer|wdt|watchdog' /proc/iomem"
echo "wrote $out"
