// SPDX-License-Identifier: GPL-2.0
/*
 * mi2s_clk: run one LPASS MI2S port's clocks through the ADSP's AFE, with no sound card (#14).
 *
 * insmod mi2s_clk.ko port=<q6afe port index> [bclk=1536000] [sd=1]
 *   port: dt-bindings/sound/qcom,q6dsp-lpass-ports.h, e.g. 16 PRIMARY_MI2S_RX, 18 SECONDARY_MI2S_RX,
 *         20 TERTIARY_MI2S_RX, 22 QUATERNARY_MI2S_RX
 * It opens the port as the bit and frame clock provider (48 kHz, 2 x 16 bit, I2S), sets its bit clock
 * with AFE_PARAM_ID_LPAIF_CLK_CONFIG (LPAIF_BIT_CLK: the API of this ADSP generation; the
 * AFE_MODULE_CLOCK_SET ids are newer) and starts it. The AFE sends silence. rmmod stops the port and
 * turns the clock off. The TLMM pins are not touched: mux the port's SCK/WS pins yourself.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <sound/soc.h>
#include "q6afe.h"

static int port = 16;
module_param(port, int, 0444);
static uint bclk = 1536000;
module_param(bclk, uint, 0444);
static uint sd = 1;
module_param(sd, uint, 0444);

static struct platform_device *dais;
static struct q6afe_port *afe_port;

static int __init mi2s_clk_init(void)
{
	struct q6afe_i2s_cfg cfg = {
		.sample_rate = 48000,
		.bit_width = 16,
		.num_channels = 2,
		.sd_line_mask = sd,
		.fmt = SND_SOC_DAIFMT_BP_FP | SND_SOC_DAIFMT_I2S,
	};
	struct device_node *np;
	int ret;

	np = of_find_compatible_node(NULL, NULL, "qcom,q6afe-dais");
	if (!np)
		return -ENODEV;
	dais = of_find_device_by_node(np);
	of_node_put(np);
	if (!dais)
		return -EPROBE_DEFER;

	afe_port = q6afe_port_get_from_id(&dais->dev, port);
	if (IS_ERR(afe_port)) {
		ret = PTR_ERR(afe_port);
		goto put_dev;
	}
	ret = q6afe_port_set_sysclk(afe_port, LPAIF_BIT_CLK, Q6AFE_LPASS_CLK_SRC_INTERNAL,
				    Q6AFE_LPASS_CLK_ROOT_DEFAULT, bclk, SNDRV_PCM_STREAM_PLAYBACK);
	pr_info("mi2s_clk: port %d bit clock %u Hz: %d\n", port, bclk, ret);
	if (ret)
		goto put_port;
	ret = q6afe_i2s_port_prepare(afe_port, &cfg);
	if (ret)
		goto clk_off;
	ret = q6afe_port_start(afe_port);
	pr_info("mi2s_clk: port %d start: %d\n", port, ret);
	if (ret)
		goto clk_off;
	return 0;

clk_off:
	q6afe_port_set_sysclk(afe_port, LPAIF_BIT_CLK, Q6AFE_LPASS_CLK_SRC_INTERNAL,
			      Q6AFE_LPASS_CLK_ROOT_DEFAULT, 0, SNDRV_PCM_STREAM_PLAYBACK);
put_port:
	q6afe_port_put(afe_port);
put_dev:
	put_device(&dais->dev);
	return ret;
}

static void __exit mi2s_clk_exit(void)
{
	pr_info("mi2s_clk: port %d stop: %d\n", port, q6afe_port_stop(afe_port));
	q6afe_port_set_sysclk(afe_port, LPAIF_BIT_CLK, Q6AFE_LPASS_CLK_SRC_INTERNAL,
			      Q6AFE_LPASS_CLK_ROOT_DEFAULT, 0, SNDRV_PCM_STREAM_PLAYBACK);
	q6afe_port_put(afe_port);
	put_device(&dais->dev);
}

module_init(mi2s_clk_init);
module_exit(mi2s_clk_exit);
MODULE_DESCRIPTION("Run one LPASS MI2S port's clocks through the ADSP's AFE (test)");
MODULE_LICENSE("GPL");
