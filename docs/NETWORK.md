# Networking

Tandem has its own TCP/IP stack (`kernel/net.c`): Ethernet, ARP, IPv4, ICMP, UDP, TCP, DHCP and DNS. The
UEFI versions reach the network card through the firmware's driver (Simple Network Protocol), so any
**wired** card the firmware can use for network boot should work. It connects by itself when a cable is in.

## Using it

| | |
|---|---|
| **Web** app | text browser for HTTP and HTTPS: links, headings, lists, search, back and forward |
| `ifconfig` | address and status; `ifconfig dhcp` or `ifconfig 192.168.1.50/24 192.168.1.1` to change it |
| `ping`, `nslookup`, `netstat` | as usual, Ctrl+C stops |
| `fetch [-i] [-o file] address` | get a file; also answers to `curl` and `wget` |
| `serve 8080 folder` | share a folder with other computers. There is no password: anyone on your network can read it while it runs |

Agents can use all of these through `exec`, and read the open page with `read`.

Linux, Windows and Mac programs get working sockets too: BSD sockets with poll, select, epoll and kqueue, and
Winsock with overlapped I/O and completion ports.

## HTTPS

TLS is Go's own library inside `/Programs/fetch`, not home-made. Certificates are checked against `/etc/ssl/cert.pem`,
which `build.sh` copies from the computer that builds Tandem. Pages with a bad certificate are not opened. Random numbers come from the
firmware or CPU generator mixed with timing (`rand_bytes`).

## Limits

- Wi-Fi only on the Macs in [WIFI.md](WIFI.md). Elsewhere, use a cable or a USB Ethernet adapter the firmware knows.
- No IPv6, no firewall. The only thing listening by itself is the [agent port](AGENTS.md), which asks before letting anyone in; you can switch it off. The BIOS version has no networking.
- Web shows text only: no pictures, CSS, JavaScript, forms or logins.

## Tests

`tools/testall.sh net` boots four kinds of machine and checks everything against a local server; `INTERNET=1` adds real
websites and bad certificates. `build/compat-host -l 30 program` runs a program with 3% packet loss.
