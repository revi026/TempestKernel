#ifndef __KSU_H_APP_PROFILE
#define __KSU_H_APP_PROFILE

#include "uapi/app_profile.h" // IWYU pragma: keep

/* private per-thread flag (bit 63 of thread_info.flags, which is 64 bit on
 * arm64): inherited by children, stops escape_with_root_profile()
 */
#define TIF_KSU_DISABLE_ESCAPE_WITH_ROOT 63

// Escalate current process to root with the appropriate profile
int escape_with_root_profile(void);

void escape_to_root_for_init(void);

#endif
