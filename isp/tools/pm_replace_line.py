#!/usr/bin/env python3
# 用 out/pm_line.md 的内容替换 project_memory.md 里那一条「启动入口/桌面快捷方式」条目（幂等）。
import io, sys, os

PM = "/mnt/d/K50-Debian/docs/project_memory.md"
NEW = "/mnt/d/K50-Debian/out/pm_line.md"

with io.open(PM, encoding="utf-8") as f:
    lines = f.readlines()
with io.open(NEW, encoding="utf-8") as f:
    new_line = f.read()
if not new_line.endswith("\n"):
    new_line += "\n"

hit = None
for i, ln in enumerate(lines):
    if "桌面快捷方式（2026-10-30 v168" in ln or "启动入口（2026-10-31 修订" in ln:
        hit = i
        break

if hit is None:
    print("!! 没找到目标行，未修改")
    sys.exit(1)

lines[hit] = new_line
with io.open(PM, "w", encoding="utf-8") as f:
    f.writelines(lines)
print("replaced line %d" % (hit + 1))
print(new_line[:80] + " ...")
