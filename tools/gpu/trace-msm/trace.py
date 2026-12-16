# Insert temporary "a4xx_trace" prints (with a 300 ms pause, so the kernel log stream gets
# each one out before a crash) into msm's GPU power-up and a4xx_hw_init (#9). Run by build.sh,
# which puts the files back afterwards.
import sys
T = '\tpr_info("a4xx_trace: %s\\n"); msleep(300);\n'
def edit(path, anchors):
    s = open(path).read()
    if '#include <linux/delay.h>' not in s:
        s = '#include <linux/delay.h>\n' + s
    for a, tag, before in anchors:
        assert s.count(a) == 1, (path, a)
        s = s.replace(a, (T % tag) + a if before else a + (T % tag))
    open(path, 'w').write(s)
A = '/src/drivers/gpu/drm/msm/adreno/a4xx_gpu.c'
edit(A, [
    ('\tif (adreno_is_a405(adreno_gpu)) {\n\t\tgpu_write(gpu, REG_A4XX_VBIF_ROUND_ROBIN_QOS_ARB', 'hw_init: start, VBIF next', True),
    ('\t/* Make all blocks contribute to the GPU BUSY perf counter */\n', 'VBIF done', True),
    ('\tgpu_write(gpu, REG_A4XX_RB_GMEM_BASE_ADDR,', 'RBBM ctl done, GMEM base next', True),
    ('\t/* Turn on performance counters: */\n', 'GMEM base done', True),
    ('\ta4xx_enable_hwcg(gpu);\n', 'UCHE/CP_DEBUG/regfile done, hwcg next', True),
    ('\t/* setup access protection: */\n', 'hwcg done, CP_PROTECT next', True),
    ('\tgpu_write(gpu, REG_A4XX_RBBM_INT_0_MASK, A4XX_INT0_MASK);\n', 'CP_PROTECT done, INT_0_MASK next', True),
    ('\tret = adreno_hw_init(gpu);\n', 'INT_0_MASK done, adreno_hw_init next', True),
    ('\tgpu_write(gpu, REG_A4XX_CP_RB_CNTL,', 'adreno_hw_init done, RB next', True),
    ('\t/* Load PM4: */\n', 'RB done, PM4 next', True),
    ('\t/* Load PFP: */\n', 'PM4 done, PFP next', True),
    ('\t/* clear ME_HALT to start micro engine */\n', 'PFP done, ME start next', True),
    ('\treturn a4xx_me_init(gpu) ? 0 : -EINVAL;\n}\n', 'ME started, me_init next', True),
    ('\tif (adreno_is_a430(adreno_gpu)) {\n\t\tunsigned int reg;\n', 'pm_resume: msm_gpu_pm_resume done', True),
])
D = '/src/drivers/gpu/drm/msm/adreno/adreno_device.c'
edit(D, [
    ('\tpm_runtime_enable(&pdev->dev);\n', 'load_gpu: firmware loaded, runtime PM next', True),
    ('\tmutex_lock(&gpu->lock);\n\tret = msm_gpu_hw_init(gpu);\n', 'load_gpu: powered up, hw_init next', True),
    ('\tpm_runtime_put_autosuspend(&pdev->dev);\n', 'load_gpu: hw_init returned', True),
])
G = '/src/drivers/gpu/drm/msm/msm_gpu.c'
edit(G, [
    ('\tret = enable_pwrrail(gpu);\n', 'pm_resume: rails next', True),
    ('\tret = enable_clk(gpu);\n', 'pm_resume: clocks next', True),
    ('\tret = enable_axi(gpu);\n', 'pm_resume: axi next', True),
])
print('trace inserted')
