#!/usr/bin/env bash
# Spare-disk detection in scripts/install-storage, against a stubbed
# lsblk/findmnt. Runs on bash 3.2+.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"

# Fusion-like iMac: Omarchy (LUKS + btrfs) on the NVMe SSD, nothing on the
# SATA hard disk, plus a USB stick, zram swap and a second btrfs device.
findmnt() { printf 'root-uuid\nboot-uuid\n'; }
lsblk() {
    case "$*" in
        "-dnpro NAME,TYPE,RM,TRAN")
            printf '%s\n' "/dev/nvme0n1 disk 0 nvme" "/dev/sda disk 0 sata" \
                "/dev/sdb disk 1 usb" "/dev/zram0 disk 0 " "/dev/sdc disk 0 sata" ;;
        "-nro MOUNTPOINT /dev/nvme0n1") printf '\n/boot\n\n/\n' ;;
        "-nro MOUNTPOINT /dev/zram0") printf '[SWAP]\n' ;;
        "-nro MOUNTPOINT "*) printf '\n\n' ;;
        "-nro UUID /dev/sdc") printf 'root-uuid\n' ;;
        "-nro UUID "*) printf 'old-hfs-uuid\n' ;;
        *) echo "unexpected lsblk $*" >&2; return 1 ;;
    esac
}

# shellcheck source=../install-storage
source "$here/../install-storage"
got="$(list_spare_disks)"
[[ "$got" == "/dev/sda" ]] || { echo "FAIL: spare disks: '$got'"; exit 1; }
echo "install-storage spare-disk detection: ok"
