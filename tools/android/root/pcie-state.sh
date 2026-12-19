#!/system/bin/sh
# The PCIe root port's state and the live device tree, as root (#12):
#   bash tools/android/root.sh tools/android/root/pcie-state.sh
# Copies /sys/firmware/fdt to /data/local/tmp/fdt-android.dtb (adb pull it), then prints the root
# port's config space (its PCIe capability: Link Status at +0x12) and the PCIe/Wi-Fi nodes' status.
cp /sys/firmware/fdt /data/local/tmp/fdt-android.dtb && chmod 0644 /data/local/tmp/fdt-android.dtb
echo "== root port 0001:00:00.0 config, 0x00-0xff"
xxd -l 256 /sys/bus/pci/devices/0001:00:00.0/config
echo "== power"
cat /sys/bus/pci/devices/0001:00:00.0/power/runtime_status /sys/bus/pci/devices/0001:00:00.0/current_link_speed /sys/bus/pci/devices/0001:00:00.0/current_link_width 2>&1
echo "== qcom-pcie driver"
ls /sys/bus/platform/drivers/qcom-pcie/
cat /sys/bus/platform/devices/fc528000.pcie/power/runtime_status 2>&1
