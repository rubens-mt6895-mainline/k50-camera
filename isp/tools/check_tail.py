#!/usr/bin/env python3
"""检查 RAW 帧是否存在尾部截断（最后若干行被零填充）。

p_fbc_wait 的作用是"等 DMA 写完再改 IMGO 基址"；把它调小的风险正是尾部截断。
raw10_decode --check 只看帧头与尺寸，发现不了这种截断，所以需要这个检查。

用法：
    python3 tools/check_tail.py <file.raw> [--rows 3000] [--stride 5040]
不指定 --rows 时按文件大小推断（sizeimage / stride）。
"""
import sys

def main():
    path = sys.argv[1]
    stride = 5040
    rows = None
    a = sys.argv[2:]
    for i, x in enumerate(a):
        if x == "--stride":
            stride = int(a[i + 1])
        if x == "--rows":
            rows = int(a[i + 1])

    data = open(path, "rb").read()
    if rows is None:
        rows = len(data) // stride
    print(f"文件 {len(data)} 字节, stride={stride}, rows={rows}")

    if len(data) < stride * rows:
        print("!! 文件比预期短，本身就是截断")
        return 1

    zero_rows = []
    for r in range(rows):
        off = r * stride
        if data[off:off + stride].count(0) == stride:
            zero_rows.append(r)

    if not zero_rows:
        print("尾部校验 PASS：没有任何一行是整行全零")
        return 0

    n_tail = len([r for r in zero_rows if r >= rows - 300])
    print(f"!! 发现 {len(zero_rows)} 行整行全零，其中末尾 300 行里 {n_tail} 行")
    print(f"!! 首批全零行号: {zero_rows[:10]}")
    if n_tail:
        print("!! 判定为尾部截断")
        return 1
    return 0

if __name__ == "__main__":
    sys.exit(main())
