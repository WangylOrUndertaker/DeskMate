#!/usr/bin/env python3
"""打印自测标记文件的年龄（秒）。

为什么单独成文件：pre-commit 是 sh 钩子，在里面嵌 python heredoc 容易因缩进/引号
在不同 git 环境下行为不一致。拆成独立脚本，钩子只取一行数字，稳定可测。

用法：python tools/dev/stamp-age.py
输出：整数秒（标记不存在或读不到时输出 999999，交给调用方判定为"过期"）
退出码恒为 0——本脚本只产出一个数字，不承担判定责任。
"""
import os
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
STAMP = os.path.join(ROOT, "build-ninja", ".selftest-passed")


def main():
    try:
        print(int(time.time() - os.path.getmtime(STAMP)))
    except Exception:
        print(999999)
    return 0


if __name__ == "__main__":
    sys.exit(main())
