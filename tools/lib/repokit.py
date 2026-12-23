# -*- coding: utf-8 -*-
"""repokit —— 仓库定位与文件读写的单一事实源（T-1019 / D-129）。

收口三类此前各脚本各抄一份的逻辑：
  ① 仓库根定位（23 个脚本各写一遍三层 dirname）；
  ② 文本读取（16 个脚本各写一个 read，编码/错误处理/相对根拼接三种口径散落）；
  ③ 文本写入（archive-docs / shard-ledger / deliver-task 各写一个 write）。

read 的口径与原各脚本逐一对齐，不改变任何既有行为：
  - 绝对路径原样读；相对路径按 base 拼接（base 缺省=仓库根）。
  - errors 缺省 "strict"（多数门禁脚本原口径）；需要容错的脚本显式传 "replace"。
  - split=True 时返回行列表（check-ui-spec 原口径，保留行号逐行检查）。
"""
from __future__ import print_function

import io
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def read(path, base=None, errors="strict", split=False):
    """读文本。相对路径按 base（缺省仓库根）拼接；绝对路径原样。"""
    if not os.path.isabs(path):
        path = os.path.join(ROOT if base is None else base, path)
    with io.open(path, "r", encoding="utf-8", errors=errors) as f:
        text = f.read()
    return text.split("\n") if split else text


def write(path, text, mkdir=False):
    """写文本（UTF-8、LF 换行）。mkdir=True 时先建父目录（archive/shard 原口径）。"""
    if mkdir:
        os.makedirs(os.path.dirname(path), exist_ok=True)
    with io.open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
