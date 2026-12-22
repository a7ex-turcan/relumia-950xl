// SPDX-License-Identifier: GPL-2.0
/*
 * Print the SoC id and revision from SMEM's socinfo item (137), the values the
 * Windows ACPI tables use to pick the GPU's clock plan (\_SB.SIDV). Prints only the
 * format, id and version words, never the serial number further in. Loads, prints,
 * and fails on purpose so it is not left loaded.
 */
#include <linux/module.h>
#include <linux/err.h>
#include <linux/soc/qcom/smem.h>

static int __init socver_init(void)
{
	size_t size;
	u32 *info = qcom_smem_get(QCOM_SMEM_HOST_ANY, 137, &size);

	if (IS_ERR(info)) {
		pr_info("socver: smem item 137: %ld\n", PTR_ERR(info));
		return -ENODEV;
	}
	pr_info("socver: format 0x%x id %u version %u.%u\n", info[0], info[1],
		info[2] >> 16, info[2] & 0xffff);
	return 0;
}
module_init(socver_init);
static void __exit socver_exit(void) {}
module_exit(socver_exit);
MODULE_LICENSE("GPL");
