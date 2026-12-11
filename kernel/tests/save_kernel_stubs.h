// Stand-ins for the kernel headers kernel/switch/diag/save.c includes, so the real file compiles for the host (compile only:
// nothing here is defined, nothing links). The calls keep the kernel's prototypes; a call that does not match one fails here.
#ifndef SWITCH_SAVE_KERNEL_STUBS_H
#define SWITCH_SAVE_KERNEL_STUBS_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/types.h>

#ifndef __unused
#define __unused __attribute__((unused))
#endif

typedef char uuid_string_t[37];
typedef struct lck_grp lck_grp_t;
typedef struct {
    int word;
} lck_spin_t;
#define LCK_GRP_DECLARE(name, label) __attribute__((unused)) lck_grp_t *name
#define LCK_SPIN_DECLARE(name, group) lck_spin_t name
void lck_spin_lock(lck_spin_t *lock);
void lck_spin_unlock(lck_spin_t *lock);

typedef struct thread_call *thread_call_t;
typedef void *thread_call_param_t;
typedef void (*thread_call_func_t)(thread_call_param_t, thread_call_param_t);
#define THREAD_CALL_PRIORITY_LOW 2
#define THREAD_CALL_OPTIONS_ONCE 1
thread_call_t thread_call_allocate_with_options(thread_call_func_t func, thread_call_param_t p0, int priority, int options);
#define THREAD_QOS_USER_INITIATED 5
thread_call_t thread_call_allocate_with_qos(thread_call_func_t func, thread_call_param_t p0, int qos_tier, int options);
bool thread_call_enter(thread_call_t call);

uint64_t mach_absolute_time(void);
void absolutetime_to_nanoseconds(uint64_t absolute, uint64_t *nanoseconds);
extern char kernel_uuid_string[];
extern uuid_string_t bootsessionuuid_string;

#define OS_LOG_DEFAULT 0
void os_log(int log, const char *format, ...);
int printf(const char *format, ...) __attribute__((format(printf, 1, 2)));
#define os_atomic_load(p, order)  (*(p))
#define os_atomic_store(p, v, order) ((void)(*(p) = (v)))
#define os_atomic_or(p, v, order) ((void)(*(p) |= (v)))
#define os_atomic_inc_orig(p, order) ((*(p))++)
#define os_atomic_xchg(p, v, order) __atomic_exchange_n((p), (v), __ATOMIC_RELAXED)
#define os_atomic_cmpxchg(p, e, v, order) \
    ({ __typeof__(*(p)) expected_ = (e); __atomic_compare_exchange_n((p), &expected_, (v), false, __ATOMIC_RELAXED, __ATOMIC_RELAXED); })

enum { kSuccess = 0 };
typedef void *DTEntry;
int SecureDTLookupEntry(void *from, const char *path, DTEntry *entry);
int SecureDTGetProperty(DTEntry entry, const char *name, const void **value, unsigned int *size);
bool PE_parse_boot_argn(const char *name, void *value, size_t size);

typedef struct vnode *vnode_t;
typedef struct vfs_context *vfs_context_t;
typedef struct ucred *kauth_cred_t;
typedef struct proc *proc_t;
typedef char *caddr_t;
enum uio_rw { UIO_READ, UIO_WRITE };
enum { UIO_SYSSPACE = 1 };
#define NULLVP ((vnode_t)0)
#define FREAD 0x1
#define FWRITE 0x2
#define IO_NOAUTH 0x1
#define IO_UNIT 0x2
#define MNT_WAIT 0x1
#ifndef O_CREAT
#define O_CREAT 0x200
#endif
#ifndef O_TRUNC
#define O_TRUNC 0x400
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0x100
#endif
int vnode_open(const char *path, int fmode, int cmode, int flags, vnode_t *vpp, vfs_context_t ctx);
int vnode_close(vnode_t vp, int flags, vfs_context_t ctx);
int vn_rdwr(enum uio_rw rw, vnode_t vp, caddr_t base, int len, off_t offset, int segflg, int ioflg, kauth_cred_t cred,
            int *aresid, proc_t p);
int VNOP_FSYNC(vnode_t vp, int waitfor, vfs_context_t ctx);
vfs_context_t vfs_context_kernel(void);
kauth_cred_t vfs_context_ucred(vfs_context_t ctx);
proc_t vfs_context_proc(vfs_context_t ctx);

struct switch_board {
    const char *name;
};
const struct switch_board *switch_board_by_compatible(const void *list, unsigned int bytes);

#endif
