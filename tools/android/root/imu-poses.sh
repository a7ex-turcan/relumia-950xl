#!/system/bin/sh
# The IMU's and the magnetometer's axes against Android's (#13), as root:
#   bash tools/android/root.sh tools/android/root/imu-poses.sh
# Samples the raw accelerometer (ICM-20x4x) and magnetometer (AK09912) every 0.5 s for 100 s
# (root.sh's limit is 120 s), one line each: t ax ay az mx my mz (raw counts). Meanwhile, hold
# the phone ~10 s in each pose: flat face up, upright (portrait, top up), on its side with the
# top to the left (landscape), flat face down. Android's axes: X to the right, Y to the top, Z
# out of the screen, so gravity reads +9.8 m/s^2 on Y upright, on X with the top to the left,
# and -9.8 on Z face down; tools/android/imu-poses.py turns the log into a mount matrix.
# Read-only (sysfs reads).
for d in /sys/bus/iio/devices/iio:device*; do
	case "$(cat $d/name)" in
	icm20x4x) A=$d ;;
	*-000c|ak09912) M=$d ;;
	esac
done
[ -n "$A" ] || { echo "no icm20x4x"; exit 1; }
echo "accel $A scale $(cat $A/in_accel_scale); magn $M"
i=0
while [ $i -lt 200 ]; do
	echo "$i $(cat $A/in_accel_x_raw) $(cat $A/in_accel_y_raw) $(cat $A/in_accel_z_raw) $(cat $M/in_magn_x_raw 2>/dev/null) $(cat $M/in_magn_y_raw 2>/dev/null) $(cat $M/in_magn_z_raw 2>/dev/null)"
	i=$((i + 1))
	sleep 0.5
done
