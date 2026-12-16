#!/usr/bin/env python3
"""K50: 兜底自动建链 —— 给 KWin 的屏幕采集流与 OBS 的接收端之间补上 PipeWire 链接。

背景：这台机器没有 PipeWire 会话管理器（或策略不建链）时，KWin 的 Stream/Output/Video
与客户端（OBS）的 Stream/Input/Video 之间永远没有 link，客户端状态卡在 "paused" 收不到帧。
本守护每 1 秒扫一次 pw-dump：只要出现「kwin 生产端 + 非 kwin 的视频接收端」且两者之间没有
link，就用 pw-link 建一条（幂等，已存在则跳过）。

用法： obs_autolink.py [--once] [--verbose]
环境： 以 k50 身份运行（需要 XDG_RUNTIME_DIR=/run/user/1000）
"""
import json
import os
import subprocess
import sys
import time

ENV = dict(os.environ)
ENV.setdefault("XDG_RUNTIME_DIR", "/run/user/1000")

PRODUCER_CLASS = "Stream/Output/Video"
CONSUMER_CLASS = "Stream/Input/Video"


def dump():
    try:
        out = subprocess.run(
            ["pw-dump"], capture_output=True, text=True, env=ENV, timeout=10
        ).stdout
        return json.loads(out)
    except Exception as exc:  # noqa: BLE001
        print("dump failed:", exc, flush=True)
        return None


def snapshot(data):
    nodes = {}
    links = set()
    for obj in data:
        typ = obj.get("type", "")
        if typ.endswith("Node"):
            info = obj.get("info", {})
            props = info.get("props", {})
            nodes[obj.get("id")] = (
                props.get("node.name", "?"),
                props.get("media.class", "?"),
                info.get("state", "?"),
            )
        elif typ.endswith("Link"):
            info = obj.get("info", {})
            links.add((info.get("output-node-id"), info.get("input-node-id")))
    return nodes, links


def main():
    once = "--once" in sys.argv
    verbose = "--verbose" in sys.argv
    while True:
        data = dump()
        if data:
            nodes, links = snapshot(data)
            producers = [
                (i, n[0]) for i, n in nodes.items() if n[1] == PRODUCER_CLASS
            ]
            consumers = [
                (i, n[0])
                for i, n in nodes.items()
                if n[1] == CONSUMER_CLASS and n[0] != "kwin_wayland"
            ]
            for pid_, pname in producers:
                for cid, cname in consumers:
                    if (pid_, cid) in links:
                        continue
                    out_port = f"{pname}:out_0"
                    in_port = f"{cname}:in_0"
                    res = subprocess.run(
                        ["pw-link", out_port, in_port],
                        capture_output=True,
                        text=True,
                        env=ENV,
                        timeout=10,
                    )
                    stamp = time.strftime("%H:%M:%S")
                    print(
                        f"{stamp} link {pid_}({out_port}) -> {cid}({in_port}) "
                        f"rc={res.returncode} {res.stdout.strip()} {res.stderr.strip()}",
                        flush=True,
                    )
            if verbose:
                print(
                    f"{time.strftime('%H:%M:%S')} nodes={len(nodes)} links={len(links)}",
                    flush=True,
                )
        if once:
            return
        time.sleep(1)


if __name__ == "__main__":
    main()
