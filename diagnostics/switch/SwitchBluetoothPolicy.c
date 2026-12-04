/* The kernel's answer to "does the Bluetooth stack run on this board": the policy writer and exec environment in
 * bsd/kern/kern_exec.c and the overlay gate in SwitchRawMount.h call it, so none of them reads the boot-arg or the
 * board's features on its own. The board is read from the registers and the device tree, which exist from early boot. */
#include <stdint.h>
#include "../../kits/SwitchBoard/SwitchBoardKernel.h"
#include "../../kits/SwitchBoard/SwitchBluetoothPolicy.h"

int switch_bluetooth_wanted_now(int arg_set);

int switch_bluetooth_wanted_now(int arg_set)
{
    const struct switch_board *board = switch_board_current();

    return switch_bluetooth_wanted(arg_set, board->features | switch_board_kernel_features(board));
}
