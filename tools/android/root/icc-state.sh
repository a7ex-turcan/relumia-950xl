#!/system/bin/sh
# Inspect MSM8994 interconnect state, bus clocks, consumer runtime PM, and dmesg (#41).
# Run via: bash tools/android/root.sh tools/android/root/icc-state.sh
echo "=== state_synced ==="
for d in /sys/devices/platform/soc@0/fc*interconnect; do
	[ -d "$d" ] && echo "  $(basename "$d"): $(cat "$d/state_synced" 2>/dev/null)"
done
echo "=== consumer runtime_status ==="
for d in /sys/devices/platform/soc@0/fd900000.display-subsystem /sys/devices/platform/soc@0/fdb00000.gpu /sys/devices/platform/soc@0/fdc00000.video-codec; do
	[ -d "$d" ] && echo "  $(basename "$d"): $(cat "$d/power/runtime_status" 2>/dev/null)"
done
echo "=== dmesg (icc / qnoc / rpm_smd / iommu fault) ==="
dmesg | grep -iE 'qcom_icc|qnoc|interconnect|fault|venus.*err' | tail -20
mount -t debugfs debugfs /sys/kernel/debug 2>/dev/null
echo "=== clocks ==="
grep -iE 'mmss_mmssnoc_axi_clk|axi_clk_src|oxili_gfx3d_clk|ocmemgx_clk' /sys/kernel/debug/clk/clk_summary 2>/dev/null | cut -c1-90
echo "=== interconnect_summary (active consumers) ==="
grep -E '^(mas_apps_proc|mas_oxili|mas_mnoc_bimc|slv_ebi) |display-subsystem|fdb00000\.gpu|fdc00000\.video-codec' /sys/kernel/debug/interconnect/interconnect_summary 2>/dev/null | head -40
umount /sys/kernel/debug 2>/dev/null
echo "=== battery ==="
cat /sys/class/power_supply/battery/capacity /sys/class/power_supply/battery/voltage_now /sys/class/power_supply/battery/current_now /sys/class/power_supply/battery/temp /sys/class/power_supply/usb/input_current_limit 2>/dev/null | tr '\n' ' '; echo
