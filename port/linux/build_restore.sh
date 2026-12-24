#!/bin/bash
# Builds the restore tools (third_party) as a program for this Linux machine: build/linux/restore/restore.
# Debian/Ubuntu: clang libcurl4-openssl-dev libzip-dev zlib1g-dev. Only for trying installs; the app is not built here.
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TP="$ROOT/third_party"
OUT="$ROOT/build/linux/restore"
mkdir -p "$OUT"
COMMON=(-O2 -g -w -D_GNU_SOURCE -include "$ROOT/port/linux/restore_config.h" -I"$TP" -I"$TP/libusb-1.0"
        -I"$TP/libplist/include" -I"$TP/libimobiledevice-glue/include" -I"$TP/libusbmuxd/include"
        -I"$TP/libimobiledevice/include" -I"$TP/libimobiledevice" -I"$TP/libtatsu/include"
        -I"$TP/libirecovery/include" -I"$TP/mbedtls/include" '-DPACKAGE_VERSION="henge"')
LIST="$OUT/objects"
: > "$LIST"

compile() { # name extra-flags... -- files...
    local name=$1 flags=() f o
    shift
    while [ "$1" != "--" ]; do flags+=("$1"); shift; done
    shift
    mkdir -p "$OUT/$name"
    for f in "$@"; do
        o="$OUT/$name/$(basename "$f" .c).o"
        echo "$o" >> "$LIST"
        if [ "$f" -nt "$o" ]; then
            while [ "$(jobs -rp | wc -l)" -ge "$(nproc)" ]; do wait -n || true; done
            clang "${COMMON[@]}" -I"$(dirname "$f")" "${flags[@]}" -c "$f" -o "$o" || echo "FAILED: $f" >&2 &
        fi
    done
}

compile mbedtls -I"$TP/mbedtls/library" -- "$TP"/mbedtls/library/*.c
compile plist -I"$TP/libplist/libcnary/include" -- "$TP"/libplist/src/*.c "$TP"/libplist/libcnary/node*.c
compile glue -- "$TP"/libimobiledevice-glue/src/*.c
compile muxc '-DPACKAGE_STRING="libusbmuxd"' -- "$TP"/libusbmuxd/src/*.c
compile imd -DHAVE_MBEDTLS '-DPACKAGE_STRING="libimobiledevice"' -I"$TP/libimobiledevice/src" \
    -I"$TP/libimobiledevice/common" -- "$TP"/libimobiledevice/src/*.c "$TP"/libimobiledevice/common/*.c
compile tatsu -- "$TP"/libtatsu/src/*.c
compile irecv -- "$TP"/libirecovery/src/libirecovery.c
compile muxd '-DPACKAGE_NAME="usbmuxd"' -Dmain=usbmuxd_main -Dlog_level=usbmuxd_log_level -- "$TP"/usbmuxd/src/*.c
compile idr -I"$TP/idevicerestore/src" -DIDEVICERESTORE_NOMAIN '-DPACKAGE_NAME="idevicerestore"' -- \
    "$TP"/idevicerestore/src/*.c
compile host -I"$ROOT/core" -I"$ROOT/host" -I"$ROOT/devices" -- "$ROOT"/host/libusb_shim.c "$ROOT"/host/install.c \
    "$ROOT"/host/usb_host.c "$ROOT"/port/linux/restore.c
wait
clang -o "$OUT/restore" $(cat "$LIST") -lcurl -lzip -lz -lpthread -lm
echo "$OUT/restore"
