set -e
cd /mnt/d/K50-Debian/refs/stock_hal
if [ ! -f /tmp/hal.dis ]; then aarch64-linux-gnu-objdump -d libgf_hal.so > /tmp/hal.dis; fi
echo "=== gf_hal_irq ==="
awk '/<gf_hal_irq@@Base>:/{f=1} f{print} f&&/^$/{exit}' /tmp/hal.dis | head -70
echo "=== refs to 4ff9c / 4ffac / 0x4ff ==="
grep -n "0x4ff9c\|0x4ffac\|#0x4ff" /tmp/hal.dis | head -20
