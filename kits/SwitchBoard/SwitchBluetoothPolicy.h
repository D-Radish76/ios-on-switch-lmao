// SPDX-License-Identifier: BSD-2-Clause-Patent
// Whether the Bluetooth stack runs: bluetoothd, its HCI transport variable, audiomxd (which follows it) and the BlueTool
// stand-in's overlay. One answer for the launchd policy, the exec environment and the overlay gate.
#ifndef SWITCH_BLUETOOTH_POLICY_H
#define SWITCH_BLUETOOTH_POLICY_H

#include <stdint.h>

#include "SwitchBoard.h"

// The stack runs only where the kernel starts drivers/SwitchBluetooth, which needs the board's WIRELESS feature, and
// not when the boot-arg switch-no-bt turns it off. Without the driver there is no HCI control for bluetoothd to open.
// `features` is the board's full set (the mask and the kernel's own bits).
static inline int switch_bluetooth_wanted(int arg_set, uint32_t features)
{
    return !arg_set && (features & SWITCH_FEATURE_WIRELESS) == SWITCH_FEATURE_WIRELESS;
}

#endif
