#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
51 电子秤精简版 · 一键编译脚本

用法：
    python build.py

产物：
    build/out/scale.hex      <- STC-ISP 烧录用
    build/out/scale.mem      <- ROM / RAM 占用报告

工具链：
    SDCC 4.x（免费，没有 Keil 评估版 2KB 代码限制）
    默认找 F:\\sdcc\\bin，也可设环境变量 SDCC_HOME，或把它的 bin 加进 PATH。
"""

import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.abspath(__file__))     # .../build
PROJ = os.path.dirname(ROOT)                          # .../czmk-lite
SRC = os.path.join(PROJ, "src")
OUT = os.path.join(ROOT, "out")

SOURCES = ["main.c", "hx711.c", "lcd1602_par.c", "uart.c"]

CODE_SIZE = 8192          # STC89C52RC: 8KB Flash

SDCC_CANDIDATES = [
    os.environ.get("SDCC_HOME", ""),
    r"F:\sdcc",
    r"C:\sdcc",
    r"C:\Program Files\SDCC",
]


def find_sdcc():
    for c in SDCC_CANDIDATES:
        if not c:
            continue
        exe = os.path.join(c, "bin", "sdcc.exe")
        if os.path.isfile(exe):
            return os.path.join(c, "bin")
    from shutil import which
    exe = which("sdcc")
    return os.path.dirname(exe) if exe else None


def run(args, cwd, env):
    proc = subprocess.run(
        args, cwd=cwd, env=env,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        universal_newlines=True, errors="replace",
    )
    out = proc.stdout or ""
    for line in out.splitlines():
        s = line.strip()
        if s and ("error" in s.lower() or "warning" in s.lower()):
            print("      | " + s)
    return proc.returncode, out


def report(hex_path):
    size = os.path.getsize(hex_path) if os.path.isfile(hex_path) else 0

    lo, hi, bad, lines = 0xFFFF, 0, 0, 0
    with open(hex_path) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            lines += 1
            if not line.startswith(":"):
                bad += 1
                continue
            b = bytes.fromhex(line[1:])
            if len(b) != b[0] + 5 or (sum(b) & 0xFF) != 0:
                bad += 1
                continue
            if b[3] == 0:
                addr = (b[1] << 8) | b[2]
                lo = min(lo, addr)
                hi = max(hi, addr + b[0] - 1)

    print("\n" + "=" * 60)
    print("编译成功（SDCC）")
    print("    hex       : %s" % hex_path)
    print("    文件大小  : %d 字节（文本）" % size)
    print("    hex 行数  : %d" % lines)
    print("    校验和    : %s" % ("全部通过" if bad == 0 else "%d 行有问题" % bad))
    if hi >= lo:
        print("    flash 占用: 0x%04X - 0x%04X = %d 字节 / %d 字节（%.0f%%）"
              % (lo, hi, hi - lo + 1, CODE_SIZE, (hi - lo + 1) * 100.0 / CODE_SIZE))
    print("-" * 60)
    print("烧录：STC-ISP -> 芯片 STC89C52RC -> 载入上面的 hex")
    print("      -> 点\"下载/编程\" -> 给开发板断电再上电（冷启动）")
    print("=" * 60)
    return 0 if bad == 0 else 1


def main():
    print("工程目录：%s" % PROJ)

    sdcc_bin = find_sdcc()
    if not sdcc_bin:
        print("[错误] 找不到 SDCC。")
        print("       下载：https://sourceforge.net/projects/sdcc/files/sdcc-win64/")
        print("       装完设 SDCC_HOME=<安装目录>，或把它的 bin 加进 PATH。")
        return 1

    sdcc = os.path.join(sdcc_bin, "sdcc.exe")
    packihx = os.path.join(sdcc_bin, "packihx.exe")
    print("SDCC   : %s" % sdcc)

    # Windows 上 sdcpp 靠 PATH 找 cc1，官方包里的 cc1 没有 .exe 后缀
    cc1 = os.path.join(sdcc_bin, "cc1")
    cc1exe = os.path.join(sdcc_bin, "cc1.exe")
    if os.path.isfile(cc1) and not os.path.isfile(cc1exe):
        shutil.copyfile(cc1, cc1exe)
        print("        （已自动补上 cc1.exe）")

    env = dict(os.environ)
    env["PATH"] = sdcc_bin + os.pathsep + env.get("PATH", "")

    if not os.path.isdir(OUT):
        os.makedirs(OUT)

    common = ["-mmcs51", "--model-small",
              "--code-loc", "0x0000", "--code-size", str(CODE_SIZE)]

    print("\n[1] 编译源码")
    for name in SOURCES:
        print("  -> %s" % name)
        rc, _ = run([sdcc] + common + ["-c", os.path.join(SRC, name)], SRC, env)
        if rc != 0:
            print("[失败] %s 编译未通过" % name)
            return 1

    print("\n[2] 链接")
    rels = [os.path.join(SRC, os.path.splitext(n)[0] + ".rel") for n in SOURCES]
    ihx = os.path.join(OUT, "scale.ihx")
    rc, _ = run([sdcc] + common + ["--out-fmt-ihx"] + rels + ["-o", ihx], SRC, env)
    if rc != 0:
        print("[失败] 链接未通过")
        return 1

    print("\n[3] 生成 Intel HEX")
    proc = subprocess.run([packihx, ihx], cwd=OUT, env=env,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          universal_newlines=True, errors="replace")
    text = proc.stdout or ""
    records = [ln.strip() for ln in text.splitlines() if ln.strip().startswith(":")]
    if proc.returncode != 0 or not records:
        print("[失败] packihx 失败")
        print(text)
        return 1

    hex_path = os.path.join(OUT, "scale.hex")
    with open(hex_path, "w") as f:
        f.write("\n".join(records) + "\n")

    return report(hex_path)


if __name__ == "__main__":
    sys.exit(main())