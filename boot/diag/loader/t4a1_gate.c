#include <stdint.h>
#include "t4a1.h"

uint32_t switch_t4a1_read32(uint32_t address);
void switch_t4a1_write32(uint32_t address, uint32_t value);

/* Every T4-A1 access goes through here, and the allowlist decides before the address is used. */
__attribute__((noinline)) uint32_t switch_t4a1_access(unsigned reg, int write, uint32_t value)
{
    if (write ? !switch_t4a1_may_write(reg, value) : !switch_t4a1_may_read(reg, T4A1_WIDTH))
        return 0;
    const uint32_t address = switch_t4a1_address(reg);
    if (!address)
        return 0;
    if (write) {
        switch_t4a1_write32(address, value);
        return 0;
    }
    return switch_t4a1_read32(address);
}
