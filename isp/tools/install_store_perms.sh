#!/bin/bash
# install_store_perms.sh - (1) 开机把 /var/lib/goodixta 交还给 k50；(2) 部署最新的录入脚本。
# 2026-10-31：系统切到 image mode（overlayfs + squashfs 镜像）后，store 里的文件
# 会随镜像以 root:root 0600 出现，而以 k50 身份跑的录入程序因此报 1034/1035。
# 这个 oneshot 每次开机修一次，和镜像重建解耦。
set -eu
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key

cat > /tmp/k50-fp-store.service <<'EOF'
[Unit]
Description=K50 Goodix fingerprint store ownership (image-mode fix)
After=local-fs.target
Before=graphical.target

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/bin/sh -c 'chown -R k50:k50 /var/lib/goodixta && chmod 700 /var/lib/goodixta && chmod 600 /var/lib/goodixta/*'

[Install]
WantedBy=multi-user.target
EOF

scp -o BatchMode=yes -i "$KEY" /tmp/k50-fp-store.service "$DEV:/etc/systemd/system/" >/dev/null
scp -o BatchMode=yes -i "$KEY" tools/fp_enroll_gate.sh "$DEV:/opt/goodixta/fp_enroll_gate.sh" >/dev/null

ssh -o BatchMode=yes -i "$KEY" "$DEV" '
	set -e
	chmod 755 /opt/goodixta/fp_enroll_gate.sh
	systemctl daemon-reload
	systemctl enable --now k50-fp-store.service >/dev/null 2>&1 || true
	systemctl start k50-fp-store.service
	echo "--- unit ---"
	systemctl is-enabled k50-fp-store.service; systemctl is-active k50-fp-store.service
	echo "--- store ---"
	ls -ln /var/lib/goodixta | head -10
	echo "--- gate script ---"
	grep -n "^V=" /opt/goodixta/fp_enroll_gate.sh
	bash -n /opt/goodixta/fp_enroll_gate.sh && echo "syntax OK"
'
