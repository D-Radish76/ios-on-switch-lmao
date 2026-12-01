// SPDX-License-Identifier: GPL-2.0-only
/*
 * A stalled or crashed thread's user addresses and frame chain as text (stall_snapshot.h). Debug kernels only.
 *
 * The chain is read with copyinmap, which can fault, so this runs on a thread call or in the crashing thread's own
 * context, never under a lock. switch_stall_walk_step (stall.h) trusts nothing in the chain.
 */

#include <switch/xnu.h>

#include "stall_snapshot.h"

#include <kern/task.h>
#include <ptrauth.h>
#include <vm/vm_kern.h>
#include <vm/vm_map.h>
#include <vm/vm_shared_region.h>
#if XNU_12377_121_6
#include <vm/vm_kern_xnu.h>
#include <vm/vm_shared_region_xnu.h>
#endif

#include "stall.h"

#if DEVELOPMENT || DEBUG

static bool read_record(void *ctx, uint64_t addr, uint64_t record[2])
{
    return copyinmap((vm_map_t)ctx, addr, record, 2 * sizeof(uint64_t)) == KERN_SUCCESS;
}

void switch_stall_put_address(struct stall_line *l, task_t task, const char *label, uint64_t pc)
{
    const struct vm_shared_region *sr = task->shared_region;
    uint64_t value;

    pc = (uint64_t)ptrauth_strip((void *)pc, ptrauth_key_return_address);
    switch (switch_stall_user_where(pc, sr ? sr->sr_base_address : 0, sr ? sr->sr_size : 0, sr ? sr->sr_slide : 0,
                                    task->mach_header_vm_address, &value)) {
    case SWITCH_STALL_DSC:
        switch_stall_put(l, "%sdsc 0x%llx", label, value);
        break;
    case SWITCH_STALL_MAIN:
        switch_stall_put(l, "%smain+0x%llx", label, value);
        break;
    case SWITCH_STALL_RAW:
    default:
        switch_stall_put(l, "%s0x%llx", label, value);
        break;
    }
}

void switch_stall_put_user(struct stall_line *l, const struct stall_snapshot *ss)
{
    struct switch_stall_walk walk = {.fp = ss->fp};
    vm_map_t map;
    uint64_t ret;

    if (ss->pc == 0 && !ss->user_regs) {
        return;
    }
    switch_stall_put_address(l, ss->task, " user pc ", ss->pc);
    switch_stall_put_address(l, ss->task, " lr ", ss->lr);
    map = get_task_map_reference(ss->task);
    if (map == VM_MAP_NULL) {
        return;
    }
    switch_stall_put(l, ", frames");
    for (unsigned int i = 0; i < STALL_UFRAMES && switch_stall_walk_step(&walk, read_record, map, &ret); i++) {
        switch_stall_put_address(l, ss->task, " ", ret);
    }
    vm_map_deallocate(map);
}

bool switch_stall_put_user_more(struct stall_line *l, const struct stall_snapshot *ss)
{
    struct switch_stall_walk walk = {.fp = ss->fp};
    unsigned int total = 0, printed = 0;
    bool worth;
    vm_map_t map;
    uint64_t ret;

    if (ss->pc == 0 && !ss->user_regs) {
        return false;
    }
    map = get_task_map_reference(ss->task);
    if (map == VM_MAP_NULL) {
        return false;
    }
    while (total < STALL_UFRAMES && switch_stall_walk_step(&walk, read_record, map, &ret)) {
        total++;
    }
    if (walk.end == SWITCH_STALL_WALK_MORE) {
        switch_stall_put(l, " frames after the first %u:", STALL_UFRAMES);
        while (printed < STALL_UFRAMES_MORE && switch_stall_walk_step(&walk, read_record, map, &ret)) {
            switch_stall_put_address(l, ss->task, " ", ret);
            printed++;
        }
    }
    worth = printed > 0 || switch_stall_walk_odd(walk.end);
    if (worth) {
        switch_stall_put(l, "; the walk ends at %s after %u frames", switch_stall_walk_end_name(walk.end),
                         total + printed);
    }
    vm_map_deallocate(map);
    return worth;
}

#endif /* DEVELOPMENT || DEBUG */
