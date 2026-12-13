#!/bin/bash
# 把 k50-fp-enroll.desktop 钉进 GNOME dash（favorite-apps），以 k50 身份、带会话 dbus。
set -eu
export XDG_RUNTIME_DIR=/run/user/1000
export DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus

APP=k50-fp-enroll.desktop
cur=$(gsettings get org.gnome.shell favorite-apps)
echo "current: $cur"

if printf '%s' "$cur" | grep -q "$APP"; then
	echo "already pinned"
else
	# 去掉首尾方括号，前置新项
	inner=${cur#[}
	inner=${inner%]}
	inner=$(printf '%s' "$inner" | sed 's/^ *//')
	if [ -n "$inner" ]; then
		new="['$APP', $inner]"
	else
		new="['$APP']"
	fi
	echo "setting: $new"
	gsettings set org.gnome.shell favorite-apps "$new"
fi

echo "now: $(gsettings get org.gnome.shell favorite-apps)"
echo "--- dash 顺序验证（第一个是文件管理器，第二个应是本入口）"
