// Apple's headers turn string.h's copies into the checked builtins with the destination's size from the expression as written
// (what the XNU build does). Forced into the host build of save.c, so a copy that writes past the object its destination names,
// as a row of a table filled with the whole table's size, fails to compile here and not in the kernel build. clang only.
#ifndef SWITCH_SAVE_FORTIFY_H
#define SWITCH_SAVE_FORTIFY_H

#include <string.h>

#if defined(__clang__)
#undef memcpy
#undef memmove
#undef memset
#undef strncpy
#define memcpy(dst, src, n)    __builtin___memcpy_chk(dst, src, n, __builtin_object_size(dst, 1))
#define memmove(dst, src, n)   __builtin___memmove_chk(dst, src, n, __builtin_object_size(dst, 1))
#define memset(dst, c, n)      __builtin___memset_chk(dst, c, n, __builtin_object_size(dst, 1))
#define strncpy(dst, src, n)   __builtin___strncpy_chk(dst, src, n, __builtin_object_size(dst, 1))
#endif

#endif
