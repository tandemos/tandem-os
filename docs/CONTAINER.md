# Tandem in a container

`docker run`, and Tandem is on a web page. Works with Docker and Podman, on Intel and ARM.

```bash
docker/build.sh
docker run --rm -p 127.0.0.1:6080:6080 tandem        # then open http://localhost:6080
```

Inside is a small virtual machine (QEMU) that starts the normal disc, and a page that shows its screen (noVNC). A container can't start an
operating system by itself: containers share the kernel of the computer they run on, and Tandem brings its own.

| | |
|---|---|
| `-v tandem:/data` | keeps the disk Tandem can be installed on. Without it everything is gone when the container ends |
| `-p 127.0.0.1:4777:4777` | lets agents on this computer reach it (docs/AGENTS.md) |
| `-e TANDEM_PASSWORD=...` | asks for a password; only the first 8 letters count |
| `-e TANDEM_MEM=4096 -e TANDEM_CORES=4` | memory in MB, processor cores |
| `--device /dev/kvm --group-add $(stat -c %g /dev/kvm)` | Linux only: uses the real processor, which is much faster |

`docker compose -f docker/compose.yaml up` does the usual things.

**Keep the `127.0.0.1:` in front of the port.** Without it, everybody on your network can use this Tandem. The page itself isn't encrypted,
and the password is only meant to keep people at home out. Other websites in your browser can't open the screen.

On a Mac or Windows there is no `/dev/kvm`, so the processor is imitated: the desktop is fine, 3D games are slow. There, `./run.sh --arm`
is much faster. No sound, and no Wi-Fi driver: it uses the container's network.

An image contains everything your build does. If `wifi/` or `trust/` were there, don't publish it; `docker/build.sh` says so.
