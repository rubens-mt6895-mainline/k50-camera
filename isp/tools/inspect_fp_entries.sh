#!/bin/bash
# 查清设备上「指纹录入」入口到底有几个、各自指向什么，以及桌面图标的显示条件。
set -u
echo "===== DE / session ====="
ps -u 1000 -o comm= | sort -u | grep -iE 'gnome|plasma|kwin|xfce|lxqt|mate|nautilus|dolphin|nemo' || echo "(none matched)"
echo
echo "===== XDG_SESSION / DISPLAY ====="
for p in $(ps -u 1000 -o pid= | head -40); do
	if [ -r /proc/$p/environ ] && tr '\0' '\n' < /proc/$p/environ | grep -q '^XDG_SESSION_DESKTOP='; then
		tr '\0' '\n' < /proc/$p/environ | grep -E '^(XDG_SESSION_DESKTOP|XDG_CURRENT_DESKTOP|DESKTOP_SESSION|XDG_SESSION_TYPE|DISPLAY|WAYLAND_DISPLAY)=' | sed "s/^/  pid $p /"
		break
	fi
done
echo
echo "===== applications 里所有指纹相关 .desktop ====="
grep -il -E 'fingerprint|指纹|goodix|fp-enroll|fp_enroll' /usr/share/applications/*.desktop /home/k50/.local/share/applications/*.desktop 2>/dev/null | while read -r f; do
	echo "--- $f"
	grep -E '^(Name|Exec|Terminal|Icon|Hidden|NoDisplay)=' "$f" | sed 's/^/    /'
done
echo
echo "===== /usr/local/bin 指纹入口 ====="
ls -l /usr/local/bin 2>/dev/null | grep -iE 'fp|finger' || echo "(none)"
echo
echo "===== /opt/goodixta 脚本 ====="
ls -l /opt/goodixta/*.sh 2>/dev/null || echo "(none)"
echo
echo "===== k50 的桌面目录与 gsettings ====="
su k50 -s /bin/bash -c '
  echo "  HOME=$HOME"
  command -v xdg-user-dir >/dev/null && echo "  DESKTOP=$(xdg-user-dir DESKTOP)"
  echo "  ~/Desktop:"; ls -la "$HOME/Desktop" 2>/dev/null | sed "s/^/    /"
  for k in org.gnome.desktop.background show-desktop-icons org.gnome.shell.extensions.ding show-home-folder-icon org.gnome.nautilus.preferences; do :; done
  echo "  gsettings show-desktop-icons: $(gsettings get org.gnome.desktop.background show-desktop-icons 2>&1)"
  echo "  gsettings DING show-home-folder-icon: $(gsettings get org.gnome.shell.extensions.ding show-home-folder-icon 2>&1)"
  echo "  gsettings DING show-trash: $(gsettings get org.gnome.shell.extensions.ding show-trash 2>&1)"
'
echo
echo "===== 菜单缓存时间戳 ====="
ls -l /usr/share/applications/ 2>/dev/null | tail -5
