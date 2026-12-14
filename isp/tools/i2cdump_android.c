/*
 * i2cdump_android.c —— 静态编译的 i2c 寄存器读取器，给 Android(HyperOS) 侧用。
 *
 * 用途：在 HyperOS 跑相机时 dump IMX582 的寄存器，与我们在 Debian 侧写完
 *       同一模式后的读回逐条 diff，差出来的就是 PD/VC2 的使能位
 *       （见 docs/CAMSV_3A_PDAF.md §11）。
 *
 * 用法: i2cdump 10 0x10 0x0100 0x0200      # 读 0x0100..0x01FF
 *       i2cdump 10 0x10 0x0112             # 读单个
 *
 * 传感器用 16-bit 寄存器地址、8-bit 数据。输出两列十六进制，可直接 diff。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>

int main(int argc, char **argv)
{
	char path[64];
	unsigned int bus, addr, start, end, i;
	int fd;

	if (argc < 4) {
		fprintf(stderr, "usage: %s BUS ADDR REG [END]\n", argv[0]);
		return 1;
	}
	bus = strtoul(argv[1], NULL, 0);
	addr = strtoul(argv[2], NULL, 0);
	start = strtoul(argv[3], NULL, 0);
	end = (argc > 4) ? strtoul(argv[4], NULL, 0) : start;

	snprintf(path, sizeof(path), "/dev/i2c-%u", bus);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		perror(path);
		return 2;
	}
	if (ioctl(fd, I2C_SLAVE, addr) < 0) {
		perror("I2C_SLAVE");
		return 3;
	}

	for (i = start; i <= end; i++) {
		unsigned char reg[2] = { (i >> 8) & 0xFF, i & 0xFF };
		unsigned char val = 0;
		struct i2c_msg msgs[2];
		struct i2c_rdwr_ioctl_data io;

		msgs[0].addr = addr; msgs[0].flags = 0;
		msgs[0].len = 2;     msgs[0].buf = reg;
		msgs[1].addr = addr; msgs[1].flags = I2C_M_RD;
		msgs[1].len = 1;     msgs[1].buf = &val;
		io.msgs = msgs; io.nmsgs = 2;

		if (ioctl(fd, I2C_RDWR, &io) < 0)
			printf("0x%04x --\n", i);
		else
			printf("0x%04x 0x%02x\n", i, val);
	}
	close(fd);
	return 0;
}
