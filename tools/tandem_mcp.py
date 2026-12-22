#!/usr/bin/env python3
"""Tandem OS MCP server (stdio, no dependencies).

Lets any MCP-capable agent (Claude Code, Claude Desktop, others) drive a running Tandem OS
VM: run ./run.sh first, then register this server, e.g.

  claude mcp add tandem-os -- python3 /path/to/tandem-os/tools/tandem_mcp.py

Tools: tandem_command (any agent-protocol command), tandem_state, tandem_shell,
tandem_screenshot (returns a PNG of the screen).
"""
import base64, json, os, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agentctl  # noqa: E402

TOOLS = [
    {"name": "tandem_command",
     "description": "Send one Tandem OS agent command and get its JSON reply. Commands: ping, help, state, apps, "
                    "windows, read <win|focused|app>, open <app> [file], close|focus|minimize|maximize <win>, "
                    "move <win> <x> <y>, resize <win> <w> <h>, type <text> (\\n = Enter), key <name>, click <x> <y>, "
                    "mouse <x> <y>, drag <x1> <y1> <x2> <y2>, exec <shell command>, launcher open|close, "
                    "style Tandem|GNOME|KDE|Mac|Windows, wallpaper <0-4>, say <text>, pet, notify <text>.",
     "inputSchema": {"type": "object", "properties": {"command": {"type": "string"}}, "required": ["command"]}},
    {"name": "tandem_state",
     "description": "Get the desktop state: boot mode, running kernel personalities, style, open windows with ids and positions, Clawd.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "tandem_shell",
     "description": "Run a Tandem shell command (ps, launchctl list, tinit list, ls, cat, uname -a, ...) and return its output.",
     "inputSchema": {"type": "object", "properties": {"command": {"type": "string"}}, "required": ["command"]}},
    {"name": "tandem_screenshot",
     "description": "Capture the Tandem OS screen as a PNG image (1024x768).",
     "inputSchema": {"type": "object", "properties": {}}},
]


def call(name, args):
    if name == "tandem_screenshot":
        path = os.path.join(tempfile.gettempdir(), "tandem_mcp_shot.png")
        agentctl.screenshot(path)
        data = base64.b64encode(open(path, "rb").read()).decode()
        return [{"type": "image", "data": data, "mimeType": "image/png"}]
    if name == "tandem_state":
        cmd = "state"
    elif name == "tandem_shell":
        cmd = "exec " + args.get("command", "")
    else:
        cmd = args.get("command", "")
    reply = agentctl.command(cmd)
    r = reply.get("result", reply.get("error"))
    return [{"type": "text", "text": r if isinstance(r, str) else json.dumps(r, indent=2)}]


def main():
    for raw in sys.stdin:
        if not raw.strip():
            continue
        msg = json.loads(raw)
        mid, method = msg.get("id"), msg.get("method")
        if mid is None:
            continue
        if method == "initialize":
            res = {"protocolVersion": msg.get("params", {}).get("protocolVersion", "2025-06-18"),
                   "capabilities": {"tools": {}},
                   "serverInfo": {"name": "tandem-os", "version": "1.0"}}
        elif method == "tools/list":
            res = {"tools": TOOLS}
        elif method == "tools/call":
            p = msg.get("params", {})
            try:
                res = {"content": call(p.get("name"), p.get("arguments") or {})}
            except Exception as e:  # report VM/connection problems to the agent
                res = {"content": [{"type": "text", "text": f"error: {e}"}], "isError": True}
        elif method == "ping":
            res = {}
        else:
            print(json.dumps({"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": "method not found"}}), flush=True)
            continue
        print(json.dumps({"jsonrpc": "2.0", "id": mid, "result": res}), flush=True)


if __name__ == "__main__":
    main()
