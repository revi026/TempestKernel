#ifndef __KSU_H_UID_POLICY
#define __KSU_H_UID_POLICY

#include <linux/types.h>

/* Interface 7 of the official driver (kernel/policy/uid_policy.c, v3.3.2), for
 * 3.18 and for this driver's list of profiles. A generation number goes up
 * whenever a profile, the default profile or the manager may have changed.
 */
u64 ksu_uid_policy_generation(void);
void ksu_uid_policy_changed(void);

int ksu_uid_policy_get_snapshot(void __user *arg);
int ksu_uid_policy_get_event_fd(void __user *arg);

#endif
