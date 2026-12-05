// SPDX-License-Identifier: BSD-2-Clause-Patent
// PE_Video, the fields NativeScanout.h reads.
#pragma once
#include <stdint.h>

struct PE_Video {
    uint64_t v_baseAddr, v_rowBytes, v_width, v_height, v_depth;
    uint32_t v_rotate;
};
