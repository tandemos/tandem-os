# Tandem OS in a container: a virtual machine, and its screen as a web page. Build it with docker/build.sh, which puts the disc next to this file.
FROM alpine:latest
RUN set -eu; case "$(uname -m)" in \
      x86_64) P="qemu-system-x86_64 ovmf" ;; \
      aarch64) P="qemu-system-aarch64 aavmf" ;; \
      *) echo "Tandem runs on x86-64 and ARM64"; exit 1 ;; esac; \
    apk add --no-cache $P qemu-hw-usb-host nginx tini; \
    mkdir /tmp/n; cd /tmp/n; apk fetch --no-cache novnc; tar -xzf novnc-*.apk 2>/dev/null; mkdir -p /srv/web; cp -r usr/share/novnc/core usr/share/novnc/vendor /srv/web/; \
    printf 'The screen is shown with noVNC (https://github.com/novnc/noVNC), core library under the MPL 2.0: https://www.mozilla.org/MPL/2.0/\nThe virtual machine is QEMU, GPL 2: https://www.qemu.org. Both come unchanged from Alpine Linux, which has their source.\n' > /srv/web/LICENSES.txt; rm -r /tmp/n; \
    adduser -D -u 1000 tandem; mkdir /data; chown tandem /data
COPY tandem.iso /srv/tandem.iso
COPY files/index.html /srv/web/index.html
COPY files/nginx.conf /etc/nginx/tandem.conf
COPY files/start.sh /usr/local/bin/tandem
USER tandem
VOLUME /data
EXPOSE 6080 4777 8080
HEALTHCHECK --interval=20s --start-period=120s CMD [ -e /tmp/tandem-on ] && if [ -n "$TANDEM_SERVE" ]; then wget -q -O /dev/null http://127.0.0.1:8080/health; else wget -q -O /dev/null http://127.0.0.1:6080/; fi
ENTRYPOINT ["/sbin/tini", "--", "tandem"]
