#!/usr/bin/env bash
cd /mnt/d/K50-Debian/refs/stock_hal
echo "=== size/md5"; ls -l gf_spi_tee.ko; md5sum gf_spi_tee.ko
echo "=== GF_IOC / ioctl names"; strings -a gf_spi_tee.ko | grep -E "GF_IOC|gf_ioctl|netlink|fingerdown|irq|SPI_CLK|RESET|POWER" | sort -u | head -50
echo "=== module params"; strings -a gf_spi_tee.ko | grep -iE "parm=|module_param|^[a-z_]+=" | head -20
