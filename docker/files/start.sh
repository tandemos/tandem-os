#!/bin/sh
# Starts Tandem in the container. TANDEM_MEM (MB), TANDEM_CORES, TANDEM_PASSWORD (up to 8 letters count). What is installed in Tandem stays in /data.
# As a server: TANDEM_SERVE=1 (a website on port 8080, from the folder /site if there is one), TANDEM_HEADLESS=1, TANDEM_RUN="a command at startup".
set -eu
A=$(uname -m); M=${TANDEM_MEM:-2048}; C=${TANDEM_CORES:-$(nproc)}; [ "$C" -gt 4 ] && C=4; rm -f /tmp/tandem-on
if [ -r /dev/kvm ] && [ -w /dev/kvm ]; then ACC="-accel kvm -cpu host"; echo "Tandem: using this computer's hardware virtualization"
else ACC="-accel tcg,thread=multi -cpu max"; echo "Tandem: no /dev/kvm here, so the processor is imitated: it works, but slowly. On Linux add: --device /dev/kvm --group-add \$(stat -c %g /dev/kvm)"; fi
first() { for f in "$@"; do [ -f "$f" ] && { echo "$f"; return; }; done; echo "Tandem: no firmware found in this image" >&2; exit 1; }
if [ "$A" = x86_64 ]; then
  F=$(first /usr/share/OVMF/OVMF_CODE.fd /usr/share/ovmf/OVMF.fd /usr/share/OVMF/OVMF_CODE_4M.fd); V=$(first /usr/share/OVMF/OVMF_VARS.fd /usr/share/OVMF/OVMF_VARS_4M.fd /dev/null 2>/dev/null || true)
  B="-machine q35 -vga std -device qemu-xhci,id=x"
else
  F=$(first /usr/share/AAVMF/QEMU_EFI-silent-pflash.raw /usr/share/AAVMF/QEMU_EFI-pflash.raw /usr/share/AAVMF/AAVMF_CODE.fd); V=$(first /usr/share/AAVMF/vars-template-pflash.raw /usr/share/AAVMF/AAVMF_VARS.fd)
  G=; [ "${ACC#-accel kvm}" != "$ACC" ] && G=,gic-version=host
  B="-machine virt$G -device ramfb -device qemu-xhci,id=x"
fi
[ -f /data/firmware.vars ] || { [ -n "$V" ] && cp "$V" /data/firmware.vars && chmod 600 /data/firmware.vars; }
FW="-drive if=pflash,format=raw,readonly=on,file=$F"; [ -f /data/firmware.vars ] && FW="$FW -drive if=pflash,format=raw,file=/data/firmware.vars"
[ -f /data/disk.img ] || truncate -s 2G /data/disk.img
S=; P=; if [ -n "${TANDEM_PASSWORD:-}" ]; then (umask 077; printf %s "$TANDEM_PASSWORD" > /tmp/pw); S="-object secret,id=pw,file=/tmp/pw"; P=",password-secret=pw"; fi
unset TANDEM_PASSWORD
nginx -e /dev/stderr -c /etc/nginx/tandem.conf &
echo "Tandem: open http://localhost:6080 (or the port you chose)"
touch /tmp/tandem-on
# what Tandem should know, as SMBIOS strings (kernel/serve.c). A comma would end the string, so it is doubled
O=; SITE=; [ -n "${TANDEM_SERVE:-}" ] && O="$O,value=tandem:serve=8080"; case "${TANDEM_HEADLESS:-}" in 1|y*) O="$O,value=tandem:headless=yes" ;; esac
if [ -d /site ] && [ -n "$(ls -A /site 2>/dev/null)" ]; then O="$O,value=tandem:site=1"; SITE="-drive if=none,id=w,format=raw,readonly=on,file=fat:ro:/site -device usb-storage,bus=x.0,drive=w"; fi
set -- ; [ -n "$O" ] && set -- "$@" -smbios "type=11$O"; [ -n "${TANDEM_RUN:-}" ] && set -- "$@" -smbios "type=11,value=tandem:run=$(printf %s "$TANDEM_RUN" | tr '\n' ' ' | sed 's/,/,,/g')"
# docker stop: files are saved first, then the machine ends
bye() { trap '' TERM INT; ( printf '\035exec sync\r\n'; sleep 2 ) | nc 127.0.0.1 4791 > /tmp/sync 2>/dev/null & sleep 2; kill "$Q" 2>/dev/null; wait "$Q" 2>/dev/null; echo "Tandem: saved and stopped"; exit 0; }
trap bye TERM INT
qemu-system-$A -name "Tandem OS" $ACC $B -smp "$C" -m "$M" $FW $S -vnc "127.0.0.1:0,websocket=127.0.0.1:5700$P" -display none -monitor none -serial tcp:127.0.0.1:4791,server=on,wait=off -parallel none "$@" $SITE \
  -drive if=none,id=d,format=raw,file=/data/disk.img -device nvme,serial=tandem,drive=d,bootindex=0 \
  -drive if=none,id=s,format=raw,file=/srv/tandem.iso,readonly=on,snapshot=off -device usb-storage,bus=x.0,drive=s,bootindex=1 \
  -device usb-kbd,bus=x.0 -device usb-tablet,bus=x.0 -netdev user,id=n,hostfwd=tcp:127.0.0.1:4770-:4777,hostfwd=tcp:127.0.0.1:4780-:8080 -device virtio-net-pci,netdev=n & Q=$!
wait "$Q"
