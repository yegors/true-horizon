"""A small client for SolidCraft's MCP server (`solidcraft-cli mcp`), over stdio.

    m = Mcp()                          # headless SolidCraft
    m = Mcp(connect="127.0.0.1:7878")  # the running SolidCraft app (Preferences > AI)
    m.call("batch", commands=[...])
"""
import base64
import json
import os
import subprocess

CLI = os.environ.get("SOLIDCRAFT_CLI", r"C:\Program Files\SolidCraft\solidcraft-cli.exe")


class McpError(RuntimeError):
    pass


class Mcp:
    def __init__(self, connect=None, token=None, allow=()):
        args = [CLI, "mcp"]
        if connect:
            args += ["--connect", connect] + (["--token", token] if token else [])
        else:
            args += ["--headless"]
        for d in allow:
            args += ["--allow-path", d]
        self.p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                  text=True, encoding="utf-8", bufsize=1)
        self.n = 0
        self.req("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                "clientInfo": {"name": "true-horizon-cabin-case", "version": "1"}})
        self._send({"jsonrpc": "2.0", "method": "notifications/initialized"})

    def _send(self, m):
        self.p.stdin.write(json.dumps(m) + "\n")
        self.p.stdin.flush()

    def req(self, method, params):
        self.n += 1
        self._send({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params})
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise McpError("SolidCraft's MCP server closed")
            m = json.loads(line)
            if m.get("id") == self.n:
                if "error" in m:
                    raise McpError(m["error"])
                return m["result"]

    def call(self, tool, **args):
        """A tool's reply: its JSON text parsed (or the text), images as PNG bytes. A tool error raises."""
        r = self.req("tools/call", {"name": tool, "arguments": args})
        out, images = [], []
        for c in r.get("content", []):
            if c.get("type") == "text":
                try:
                    out.append(json.loads(c["text"]))
                except ValueError:
                    out.append(c["text"])
            elif c.get("type") == "image":
                images.append(base64.b64decode(c["data"]))
        if r.get("isError"):
            raise McpError(f"{tool}: {json.dumps(out)[:3000]}")
        if images:
            return images[0] if not out else (out[0], images[0])
        return out[0] if len(out) == 1 else out

    def close(self):
        try:
            self.p.stdin.close()
            self.p.wait(15)
        except Exception:
            self.p.kill()
