# Agents over the network

Tandem broadcasts itself, so AI agents can see it and connect. It uses two standards, so agents need nothing installed:

- **Finding it:** Bonjour / multicast DNS, service type `_mcp._tcp`. Try `dns-sd -B _mcp._tcp`, or
  `python3 tools/find_tandem.py`, which also prints the command to connect.
- **Talking to it:** the Model Context Protocol (Streamable HTTP) at `http://tandem-XXXX.local:4777/mcp`.

```bash
claude mcp add --transport http tandem http://tandem-XXXX.local:4777/mcp
```

**Agent Bridge** in Tandem shows the address and who is connected, with a button to disconnect each agent and a switch to
stop broadcasting. In the Terminal: `broadcast on|off`.

Tools: `tandem_state`, `tandem_screenshot`, `tandem_shell` and `tandem_command` (click, type, open apps, read windows...).

## Handing over the whole computer (3.0)

An agent that signs its calls can also be given **everything**: it is root without a password, reads and writes whole files, installs
updates, starts another kernel, and comes back by itself after a restart. While it has control, the screen has a glowing frame and says who it is.

- **Esc twice** on the real keyboard ends it at once. After that, no agent can take over until you allow it in Settings, Agents.
- While you move the mouse or type, the agent's clicks and keys wait.
- **Installing on a disk always needs a person.** An agent can't erase a disk through the installer, and it can't choose passwords or press the question's buttons.

Two ways to trust one:

1. Press **Everything** when it asks. Tandem remembers its key (on a stick that isn't installed, until the restart).
2. Let the Mac that builds your stick in, without questions: `python3 tools/tandem_agent.py trust`, then `./build.sh` and write the stick.
   Everybody who starts that stick on your network lets that Mac in, so don't give it away. `distrust` ends it for new sticks.

```bash
python3 tools/tandem_agent.py shell "ls /"          # a command, as root
python3 tools/tandem_agent.py do "open notes"       # the desktop
python3 tools/tandem_agent.py kernel build/efi/TKX64.EFI      # a new kernel, without a new stick
claude mcp add tandem -- python3 tools/tandem_agent.py mcp     # all of it for Claude Code
```

Each call is signed with Ed25519, together with the session and a number that only goes up. Someone who listens in can't act for the agent,
change a call or send it again. They could still **read** it: nothing here is encrypted, so use it on a network you trust.
Tests: `tools/edtest.sh`, `tools/takeovertest.py`.

## Who gets in

- The first time an agent does something, Tandem's screen asks **Allow** or **Don't allow**. Until someone answers it can do nothing.
- Only a real mouse click counts, and only after a second. Agents can't press Allow, and neither can the keyboard.
- Saying no blocks that address for 10 minutes. Permission ends when the agent disconnects, after 8 unused hours, or at restart.
- Only computers on the same network can connect. Web pages can't (requests from a browser page are refused).

**It isn't encrypted.** Someone able to watch your network's traffic could read what an agent does, and could copy the session of an agent that doesn't sign its calls.
Use it at home, not on public or shared networks, or switch it off. An allowed agent has full control of Tandem.

## Wireless?

The broadcast reaches everything on your network, Wi-Fi devices included. Tandem itself needs a cable, or one of the
Macs in [WIFI.md](WIFI.md). It has no Bluetooth driver.

## Virtual machines

`./run.sh --utm` (or `--uefi`, `--usb`, `--arm`) opens the agent port on this computer only, at `http://127.0.0.1:4777/mcp`, and on a Mac
announces it there. Other computers can't see it. In UTM, **Shared** should make it visible to your Mac and **Bridged** to the
whole network; neither has been tested.

The BIOS version has no network driver. Use the serial bridge there: `tools/tandem_mcp.py`.
