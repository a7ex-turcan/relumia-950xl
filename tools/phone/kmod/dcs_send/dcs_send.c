// SPDX-License-Identifier: GPL-2.0-only
/*
 * cityman: send DCS commands to the panel by hand, through the panel driver's own DSI
 * devices, and read DCS registers back. For #49 (the AMOLED's low-power modes).
 *
 *   insmod dcs_send.ko cmds=28/f0,5a,5a/d20/12/30,03,00,04,ff/53,27/29 reads=0x0a,0x0e
 *
 * cmds: commands separated by '/', each a comma-separated list of hex bytes (the DCS
 * command first); "dN" waits N ms. A command goes to DSI0, then DSI1, as the panel driver
 * sends them (with qcom,sync-dual-dsi the host sends both links together on the DSI1 copy);
 * link=0 or link=1 sends it on one link only. One byte is a DCS short write, two a short
 * write with a parameter, more a long write (mipi_dsi_dcs_write_buffer). The writes run
 * first, then the reads.
 * reads: DCS commands to read, rlen bytes each, on DSI1 (the panel answers only there).
 *
 * Needs the display up (tools/display-up.sh): the msm DSI host refuses transfers while it
 * is powered down. It does its work at load and stays loaded: rmmod dcs_send before the next
 * insmod. (It used to refuse to load, -ENODEV, but busybox insmod then retries with init_module()
 * and the module's work runs twice.)
 * Build: make -C /src O=/build/kbuild ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=<this dir> modules
 */
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/string.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_panel.h>

static char *cmds = "";
static unsigned int reads[16];
static int nreads;
static unsigned int rlen = 1;
static int link = -1;
module_param(cmds, charp, 0444);
module_param_array(reads, uint, &nreads, 0444);
module_param(rlen, uint, 0444);
module_param(link, int, 0444);

/* The start of the panel driver's context (patch 0021, panel-microsoft-cityman.c). */
struct cityman_panel_head {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi[2];
};

static int send(struct mipi_dsi_device **dsi, const u8 *buf, size_t len)
{
	int i, ret;

	for (i = 0; i < 2; i++) {
		if (link >= 0 && i != link)
			continue;
		ret = mipi_dsi_dcs_write_buffer(dsi[i], buf, len);
		if (ret < 0) {
			pr_err("dcs_send: %*phN on DSI%d failed: %d\n", (int)len, buf, i, ret);
			return ret;
		}
	}
	pr_info("dcs_send: %*phN\n", (int)len, buf);
	return 0;
}

static int run_cmds(struct mipi_dsi_device **dsi)
{
	char *s, *tok, *b;
	u8 buf[64];
	unsigned int v;
	size_t n;
	int ret;

	s = kstrdup(cmds, GFP_KERNEL);
	if (!s)
		return -ENOMEM;
	b = s;
	while ((tok = strsep(&b, "/")) != NULL) {
		char *p, *byte;

		if (!*tok)
			continue;
		if (tok[0] == 'd') {
			if (kstrtouint(tok + 1, 10, &v) || v > 5000) {
				ret = -EINVAL;
				goto out;
			}
			msleep(v);
			continue;
		}
		n = 0;
		p = tok;
		while ((byte = strsep(&p, ",")) != NULL) {
			if (n == sizeof(buf) || kstrtouint(byte, 16, &v) || v > 0xff) {
				pr_err("dcs_send: bad command '%s'\n", tok);
				ret = -EINVAL;
				goto out;
			}
			buf[n++] = v;
		}
		ret = send(dsi, buf, n);
		if (ret)
			goto out;
	}
	ret = 0;
out:
	kfree(s);
	return ret;
}

static int __init dcs_send_init(void)
{
	struct cityman_panel_head *ctx;
	struct mipi_dsi_device *dsi0;
	struct device_node *np;
	u8 val[16];
	int i, ret;

	np = of_find_compatible_node(NULL, NULL, "microsoft,cityman-panel");
	if (!np)
		return -ENODEV;
	dsi0 = of_find_mipi_dsi_device_by_node(np);
	of_node_put(np);
	if (!dsi0) {
		pr_err("dcs_send: no panel DSI device\n");
		return -ENODEV;
	}
	ctx = mipi_dsi_get_drvdata(dsi0);
	if (!ctx || ctx->dsi[0] != dsi0 || !ctx->dsi[1]) {
		pr_err("dcs_send: the panel driver's context does not match\n");
		goto done;
	}
	if (!ctx->panel.prepared) {
		pr_err("dcs_send: the panel is not prepared (display down)\n");
		goto done;
	}

	ret = run_cmds(ctx->dsi);
	if (ret)
		goto done;

	if (rlen > sizeof(val))
		rlen = sizeof(val);
	for (i = 0; i < nreads; i++) {
		memset(val, 0, sizeof(val));
		ret = mipi_dsi_dcs_read(ctx->dsi[1], reads[i], val, rlen);
		if (ret < 0)
			pr_info("dcs_send: read %02x failed: %d\n", reads[i], ret);
		else
			pr_info("dcs_send: read %02x = %*phN\n", reads[i], ret, val);
	}
done:
	put_device(&dsi0->dev);
	return 0;
}
module_init(dcs_send_init);

static void __exit dcs_send_exit(void)
{
}
module_exit(dcs_send_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("cityman: send DCS commands to the panel by hand");
