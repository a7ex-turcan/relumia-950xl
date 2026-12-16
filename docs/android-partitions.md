# Android on the eMMC next to Windows 10 Mobile: the partition plan (#8, #29)

Written 17 Dec 2026. **Status:** the owner OK'd it (17 Dec, ~00:12). Steps 1–3 done 17 Dec 00:13–00:21
(`docs/log.md`): `Data` is 8 GiB, its copy is on the PC, and 18.2 GiB are free behind it. Step 4, the
W10M boot check, is next, and nothing Android is written before it passes.

## What is there now (*Live*, 17 Dec, read only)

- The eMMC: 61,071,360 sectors (29.1 GiB). The GPT holds up to 128 entries; 40 are used.
- Windows 10 Mobile and the firmware use the first 2.92 GiB:
  - boot chain and backups;
  - `EFIESP` (16 MiB);
  - `MMOS`;
  - `MainOS`: 2820 MiB, from sector 344,064.
- **`Data` (W10M user data):** from 2992 MiB (sector 6,127,616) to the last usable sector, 26.2 GiB.
  - It is **plain NTFS** (OEM ID `NTFS`, not BitLocker), with 16 KiB clusters.
  - `ntfsresize --info` (read-only): **3,429 MB in use (12.2 %)**. The volume could shrink to that, freeing 24.7 GB.
- No free space anywhere else (51 MiB in alignment gaps).

## The proposal

1. **Shrink `Data` to 8 GiB** (NTFS first, then the partition).
   - W10M keeps its data and about 4.5 GB free, enough to stay the charging and recovery OS.
   - The partition keeps its start, type, name, unique GUID and attributes. Only its end moves, because W10M may look it up by GUID.
2. **Android in the 18.2 GiB freed behind it,** 1 MiB-aligned, GPT entries 41 onwards:

| Name | Size | Filesystem | What for |
|---|---|---|---|
| `xbootldr` | 256 MiB | FAT32, type `bc13c2ff-59e6-4262-a352-b275fd779f9c` | Android's kernel, ramdisk and DTB, plus a recovery pair. systemd-boot on `EFIESP` reads its entries (#29). |
| `misc` | 1 MiB | raw | bootloader message (recovery, `init_fatal_reboot_target`) |
| `metadata` | 64 MiB | ext4 | metadata encryption, overlayfs, checkpoints |
| `super` | 6 GiB | dynamic partitions | `system`, `system_ext`, `product`, `vendor`, `odm`; non-A/B, as mainline devices without A/B do |
| `userdata` | the rest, ≈ 11.9 GiB | f2fs (or ext4), FBE | `/data` |

3. **The SD card is adoptable storage only** (owner's decision): no Android partition on it.

`EFIESP` keeps the menu and the Linux bring-up kernel. Windows' boot files are not touched.

## The steps, each logged in `docs/log.md`, from the Linux shell

1. **A fresh copy of `Data`:**
   - The 15 Dec eMMC backup predates W10M's later use.
   - `ntfsclone --save-image` writes only the 3.4 GB in use. Stream it to the PC with the phone listening (no PC-side listener), then check its SHA-256.
2. `ntfsresize -n -s 8G`: the dry run. Then the real `ntfsresize -s 8G`.
3. `sgdisk`: partition 38 again, with the same start, type, name, unique GUID and attributes, and its end at +8 GiB. Read the GPT back (primary and backup).
4. **Boot W10M** from the menu and check that it starts, keeps its data and charges. Until it does, nothing else.
5. `sgdisk`: create the Android partitions, then `mkfs` `xbootldr` (FAT32), `metadata` and `userdata`.

Tools: `tools/linux/make-alpine-tools-rootfs.sh` builds an Alpine arm64 chroot with `ntfsresize`,
`ntfsclone`, `sgdisk`, `mkfs.ext4`, `mkfs.f2fs` and `blkid`, and `tools/phone/alt.sh` runs them on the phone.

## Risks and fallbacks

- **`ntfsresize` on W10M's NTFS:** the volume checked clean (consistency pass in `--info`). If W10M won't start afterwards:
  - restore `Data` from the `ntfsclone` image and the old GPT entry;
  - failing that, use the full eMMC backup and the stock FFU in `firmware/`.
- **W10M looking `Data` up by something other than its GUID:** step 4 shows it before anything Android is written.
- **Writes the eMMC has never had:** the boot and firmware partitions above are not touched; only `Data`'s end and new entries change.

## Decisions for the owner

- The OK to write `Data` and the GPT.
- The `Data` size: 8 GiB is proposed; 6 GiB would give Android 2 GiB more.
