// SPDX-License-Identifier: GPL-2.0
/*
 * pas_meta: does TrustZone protect the PAS metadata blob while it authenticates an image (#44)?
 *
 * qcom_scm_pas_init_image() copies the image's metadata (ELF header, program headers, hash
 * segment) into a dma_alloc_coherent() buffer and hands TrustZone its physical address; mainline
 * says TZ enables memory protection on it, and keeps the buffer until auth_and_reset is done.
 * The buffer is ordinary RAM, so the linear map still covers it (cacheable) and its neighbours
 * are anyone's pages.
 *
 * A kretprobe on qcom_scm_pas_init_image() logs where the blob is once the call returns; with
 * touch=1 it then reads one word of it through the linear map, as a stray (speculative or
 * neighbouring) access would. If TZ has locked the blob, that read is an xPU violation and the
 * phone resets (PS_HOLD); if not, it reads the ELF magic and logs it.
 *
 *   insmod pas_meta.ko [touch=1]   then boot the ADSP (adsp-up.sh)
 */
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/io.h>
#include <linux/kprobes.h>
#include <linux/module.h>

static int touch;
module_param(touch, int, 0644);
MODULE_PARM_DESC(touch, "1: read the blob through the linear map after init_image returns");

struct pas_meta_call {
	struct qcom_scm_pas_context *ctx;
	u32 pas_id;
};

static int pas_meta_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct pas_meta_call *c = (void *)ri->data;

	c->pas_id = regs->regs[0];
	c->ctx = (void *)regs->regs[3];
	return 0;
}

static int pas_meta_ret(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct pas_meta_call *c = (void *)ri->data;
	long ret = regs_return_value(regs);
	phys_addr_t pa;
	u32 v;

	if (!c->ctx || ret) {
		pr_info("pas_meta: pas %u init_image returned %ld (ctx %s)\n", c->pas_id, ret,
			c->ctx ? "set" : "none");
		return 0;
	}
	pa = c->ctx->phys;
	pr_info("pas_meta: pas %u init_image done, metadata at %pa, %zd bytes\n", c->pas_id, &pa,
		c->ctx->size);
	if (touch) {
		pr_info("pas_meta: reading it through the linear map\n");
		v = READ_ONCE(*(u32 *)phys_to_virt(pa));
		pr_info("pas_meta: read %08x, no reset: not protected\n", v);
	}
	return 0;
}

static struct kretprobe pas_meta_probe = {
	.kp.symbol_name = "qcom_scm_pas_init_image",
	.entry_handler = pas_meta_entry,
	.handler = pas_meta_ret,
	.data_size = sizeof(struct pas_meta_call),
	.maxactive = 4,
};

static int __init pas_meta_init(void)
{
	int ret = register_kretprobe(&pas_meta_probe);

	if (ret)
		return ret;
	pr_info("pas_meta: probing qcom_scm_pas_init_image, touch=%d\n", touch);
	return 0;
}

static void __exit pas_meta_exit(void)
{
	unregister_kretprobe(&pas_meta_probe);
}

module_init(pas_meta_init);
module_exit(pas_meta_exit);
MODULE_DESCRIPTION("Does TrustZone protect the PAS metadata blob? (relumia-950xl #44)");
MODULE_LICENSE("GPL");
