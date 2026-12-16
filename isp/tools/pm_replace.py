#!/usr/bin/env python3
# pm_replace.py <匹配子串> <新内容文件> [目标md]
# 用新内容整行替换 project_memory.md（或其他 md）中包含该子串的第一行。幂等：替换后仍含该子串则视为已替换。
import io, sys

if len(sys.argv) < 3:
    print("用法: pm_replace.py <匹配子串> <新内容文件> [目标md]")
    sys.exit(2)
needle = sys.argv[1]
newfile = sys.argv[2]
target = sys.argv[3] if len(sys.argv) > 3 else "/mnt/d/K50-Debian/docs/project_memory.md"

with io.open(target, encoding="utf-8") as f:
    lines = f.readlines()
with io.open(newfile, encoding="utf-8") as f:
    new = f.read()
if not new.endswith("\n"):
    new += "\n"

hits = [i for i, ln in enumerate(lines) if needle in ln]
if not hits:
    print("!! 未找到包含 %r 的行" % needle)
    sys.exit(1)
if len(hits) > 1:
    print("!! 匹配到 %d 行，只替换第一行：%s" % (len(hits), [h + 1 for h in hits]))
i = hits[0]
if lines[i].strip() == new.strip():
    print("已是最新（第 %d 行），无改动" % (i + 1))
    sys.exit(0)
lines[i] = new
with io.open(target, "w", encoding="utf-8") as f:
    f.writelines(lines)
print("replaced line %d" % (i + 1))
