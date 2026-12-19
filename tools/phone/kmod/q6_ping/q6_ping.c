// SPDX-License-Identifier: GPL-2.0
/*
 * q6_ping: one APR round trip to the ADSP's core service (#14), with no sound card: asks q6core
 * whether the ADSP is ready (AVCS_CMD_ADSP_EVENT_GET_STATE, answered over apr_audio_svc) and prints
 * the answer. Needs q6core loaded and bound (tools/phone/apr-up.sh). Loads, prints, and fails on
 * purpose so it is not left loaded.
 */
#include <linux/ktime.h>
#include <linux/module.h>

bool q6core_is_adsp_ready(void);

static int __init q6_ping_init(void)
{
	ktime_t t0 = ktime_get();
	bool ready = q6core_is_adsp_ready();

	pr_info("q6_ping: ADSP %s (%lld ms)\n", ready ? "ready" : "NOT ready",
		ktime_ms_delta(ktime_get(), t0));
	return -EAGAIN;
}
module_init(q6_ping_init);
MODULE_LICENSE("GPL");
