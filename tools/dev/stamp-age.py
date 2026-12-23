#!/usr/bin/env python3
"""打印自测标记文件的年龄（秒）。

> **T-258 起已无调用点，保留仅为历史留痕。**
> 原先 pre-commit 用它实现"标记 HEAD 不匹配时宽限 12 小时"。那条判据是错的：
> 自测必然跑在提交**之前**，HEAD 必然不同 → 宽限通道永远生效 → 门禁实际退化为
> 「12 小时内跑过一次自测」，与要提交的代码无关。
> 现在改为比对**产品代码内容指纹**（`check-gate.py digest` / `product_digest`），
> 与时间、HEAD 先后都无关。改一个字节就变，没改就相同。
> 本脚本留着是为了让 `git log` 里的历史引用仍能对上；不要在新代码里调用它。

为什么原本单独成文件：pre-commit 是 sh 钩子，在里面嵌 python heredoc 容易因缩进/引号
在不同 git 环境下行为不一致。拆成独立脚本，钩子只取一行数字，稳定可测。

用法：python tools/dev/stamp-age.py
输出：整数秒（标记不存在或读不到时输出 999999，交给调用方判定为"过期"）
退出码恒为 0——本脚本只产出一个数字，不承担判定责任。
"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import ROOT
STAMP = os.path.join(ROOT, "build-ninja", ".selftest-passed")


def main():
    try:
        print(int(time.time() - os.path.getmtime(STAMP)))
    except Exception:
        print(999999)
    return 0


if __name__ == "__main__":
    sys.exit(main())
