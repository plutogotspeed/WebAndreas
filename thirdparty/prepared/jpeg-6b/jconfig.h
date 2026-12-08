/* libjpeg 6b's configuration, Android's (gtasa-android's thirdparty/jpeg-6b/jconfig.h, recovered from libGTASA.so),
   which the PC exe's code has too: 6b ships no jconfig.h, its configure writes one. tools/libsource.py puts it next
   to thirdparty/jpeg-6b's files. */
#define HAVE_PROTOTYPES
#define HAVE_UNSIGNED_CHAR
#define HAVE_UNSIGNED_SHORT
#define HAVE_STDDEF_H
#define HAVE_STDLIB_H
#undef NEED_BSD_STRINGS
#undef NEED_SYS_TYPES_H
#undef NEED_FAR_POINTERS
#undef NEED_SHORT_EXTERNAL_NAMES
#undef INCOMPLETE_TYPES_BROKEN
#define HAVE_BOOLEAN
typedef unsigned char boolean;
#define INLINE			/* empty, not __inline__: changes the inlining of jchuff.c's emit_bits */
