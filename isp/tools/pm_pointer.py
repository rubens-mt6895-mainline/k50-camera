#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pm_pointer.py -- 把 project_memory.md 第 17 行表格里的指纹指针补上 v174 / store 服务。"""
import io

P = "/mnt/d/K50-Debian/docs/project_memory.md"
src = io.open(P, encoding="utf-8").read()

OLD = "并由 v167 `pressgate` 做成「按一下抓一帧」的事件闸门 → §5「手指在位信号」"
NEW = ("并由 v167 `pressgate` 做成「按一下抓一帧」的事件闸门 → §5「手指在位信号」；"
       "现场 host = **v174**（1107 阶梯恢复 + selftest/FAKE_1107 验证），"
       "image mode 后 store 属主由开机 oneshot `k50-fp-store.service` 兜底 → §5「image mode 迁移后的加固」")
assert OLD in src
io.open(P, "w", encoding="utf-8", newline="\n").write(src.replace(OLD, NEW, 1))
print("pointer updated")
