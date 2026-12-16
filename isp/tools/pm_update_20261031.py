#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pm_update_20261031.py -- 更新 docs/project_memory.md 的指纹条目（v169~v174）。"""
import io
import sys

P = "/mnt/d/K50-Debian/docs/project_memory.md"
src = io.open(P, encoding="utf-8").read()

OLD_V169 = ("**v169 待做**：`pg_wait_press`/enroll 循环里连续 3 次 1107 就 "
            "`sensor_power_cycle()`+`bringup_chain`+`reprogram_dac_from_otp` 再重等，"
            "并记录每轮距上次复位的秒数（见 FINGERPRINT_REGFIX §14）")
NEW_V169 = ("**v169~v174 已做（2026-10-31 01:45，见 FINGERPRINT_REGFIX §15）**：1107 改成阶梯——"
            "每次先做便宜的 `milan_set_mode(6)`+`reprogram_dac_from_otp()`（~0.6s），"
            "只有连续第 2 次起才走 10s 断电重链，第 4 次中止前用 `recover_dac()` 三级兜底恢复；"
            "另有 `selftest`（5 级）与 `FAKE_1107`/`PGW_AUTO` 测试钩子，"
            "**无需手指即可验证整条恢复路径**（`RESULT: 5/5 stages ok`，FAKE_1107=5 时 "
            "cheap×4 → heavy×3 → abort-recover → 仍跑完 SAVE）。"
            "⚠️ 真实按压 16 轮的命中率仍未验证（今晚无手指）")

assert OLD_V169 in src, "v169 anchor missing"
src = src.replace(OLD_V169, NEW_V169, 1)

ANCHOR = "原「不改生产录入脚本」约束已解除。详见 [FINGERPRINT_REGFIX_20261028.md](FINGERPRINT_REGFIX_20261028.md) §13。"
assert ANCHOR in src, "13.6 anchor missing"
NEW_BULLET = ANCHOR + "\n" + (
    "- **✅ image mode 迁移后的加固（2026-10-31 01:00~01:45，v169~v174）**：系统搬到 "
    "**Debian 13.7 trixie + overlayfs image mode**（`lowerdir=/var/lib/k50/ro` ← `/images/system-current` "
    "1.95G squashfs，`upperdir=/data/upper`；写入落 `/data/upper`，换镜像不丢、清 upper 会丢）。"
    "迁移打破了 3 处：①`/var/lib/goodixta/*` 变 `root:root 0600` → TA 报 1034/1035/1063、抓不到帧，"
    "已 `chown -R k50:k50` 并新增 oneshot `k50-fp-store.service`（开机自动修，`is-enabled=enabled`）；"
    "②`goodix-fprintd.service` 在新镜像里 not-found（不影响，探针直连 `/dev/goodix_fp`，`spi0.0` 由内建驱动持有）；"
    "③录入脚本把 `PGW_TIMEOUT` 误写成 `PG_TIMEOUT` ⇒ 等待时间一直按默认 30s，已改正（默认 60s）。"
    "**当前生产版 v174**（md5 `a78b918eff432d13ae1758c9d061f15b`，919704 B），"
    "`/opt/goodixta/fp_enroll_gate.sh` 默认 `FP_HOST_VER=v174`，并在开头加了 store 可写性自检。"
    "端到端实测（以 k50 跑桌面入口那条脚本，`FP_ITERS=2 FP_PG_TIMEOUT=6`）：两次 "
    "`PGWATCH: timeout after 6080/6078ms mean≈140` → `SAVE final status=1047` → `rc=0`。"
    "`selftest` 结论：静止态四个 DAC 寄存器读 0 是正常的（传感器睡着），第一次真实 IRQ 后读回 "
    "`0x220=0x0bd8 / 0x236=0x00be / 0x238=0x00bd / 0x23a=0x00bc` 与期望一致；"
    "`gf_milan_check_sensor_dac_validity` 在 `op>2` 且 `arg1==0` 时提前返回，故 op=9 路径不会 1107，"
    "注入也复现不了（真 1107 需要真实按压造成的漂移）。工具 `tools/run_selftest.sh`、`fake1107_test.sh`、"
    "`tail_fake1107.sh`、`install_store_perms.sh`、`step_v174.sh`、`e2e_gate_test.sh`。"
    "详见 [FINGERPRINT_REGFIX_20261028.md](FINGERPRINT_REGFIX_20261028.md) §15。"
)
src = src.replace(ANCHOR, NEW_BULLET, 1)

io.open(P, "w", encoding="utf-8", newline="\n").write(src)
print("project_memory.md updated")
