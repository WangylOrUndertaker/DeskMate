# -*- coding: utf-8 -*-
"""
DeskMate DeskMate · 桌面宠物序列帧素材生成器（T-215）
------------------------------------------------------------------
程序化矢量绘制一只圆润 Q 版坐姿猫，按动画状态导出序列帧，
再横向拼成 sprite sheet 供 QML 帧时钟播放。

- 画布：512x512（3 倍超采样绘制后降采样，边缘抗锯齿）
- 皮肤：orange / grayblue / pink，色值严格对齐 PetModel.cpp 的 kSkins[]
- 状态：breathing keyboard yawn curlSleep drag confused celebrate happy
- 输出：ui/assets/pet/<skin>/<state>.png（横向 sheet）+ 预览 contact_<skin>.png
"""
import os, math
from PIL import Image, ImageDraw, ImageFont

SS = 3                      # 超采样倍数
CELL = 512
S = CELL * SS
OUT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))

SKINS = {
    # id: (主体 body, 肚皮 belly, 内耳/鼻 accent, 围巾 scarf)
    "orange":   ("#EF9648", "#FFF4E4", "#F27992", "#E64340"),
    "grayblue": ("#9AA7B5", "#F7F9FB", "#F2A3B5", "#4A90D9"),
    "pink":     ("#EFA8BC", "#FFF6F8", "#E8708F", "#D95C7A"),
}

# 每个状态的帧数与每帧毫秒（与 QML 侧 PetView 的 stateDefs 保持一致）
STATES = {
    "breathing": (8, 240),
    "keyboard":  (6, 200),
    "yawn":      (6, 260),
    "curlSleep": (4, 380),
    "drag":      (6, 130),
    "confused":  (8, 150),
    "celebrate": (10, 130),
    "happy":     (8, 150),
}

# ---------- 颜色工具 ----------
def hx(c):
    c = c.lstrip("#")
    return tuple(int(c[i:i+2], 16) for i in (0, 2, 4))

def shade(hexc, f):
    r, g, b = hx(hexc)
    return (int(r*f), int(g*f), int(b*f), 255)

def rgba(hexc, a=255):
    r, g, b = hx(hexc)
    return (r, g, b, a)

def lerp(a, b, t):
    return a + (b - a) * t

def cubic(p0, p1, p2, p3, t):
    """三次贝塞尔曲线上一点"""
    u = 1 - t
    x = u**3*p0[0] + 3*u*u*t*p1[0] + 3*u*t*t*p2[0] + t**3*p3[0]
    y = u**3*p0[1] + 3*u*u*t*p1[1] + 3*u*t*t*p2[1] + t**3*p3[1]
    return (x, y)

# ---------- 基础绘制（全部在超采样坐标系）----------
def layer():
    return Image.new("RGBA", (S, S), (0, 0, 0, 0))

def M(v):
    return int(round(v * SS))

def ellipse(d, cx, cy, rx, ry, fill, outline=None, width=0):
    d.ellipse([M(cx-rx), M(cy-ry), M(cx+rx), M(cy+ry)], fill=fill,
              outline=outline, width=M(width) if width else 0)

def rrect(d, x0, y0, x1, y1, r, fill, outline=None, width=0):
    d.rounded_rectangle([M(x0), M(y0), M(x1), M(y1)], radius=M(r),
                        fill=fill, outline=outline, width=M(width) if width else 0)

def poly(d, pts, fill, outline=None, width=0):
    d.polygon([(M(x), M(y)) for x, y in pts], fill=fill, outline=outline)
    if outline and width:
        d.line([(M(x), M(y)) for x, y in pts] + [(M(pts[0][0]), M(pts[0][1]))],
               fill=outline, width=M(width), joint="curve")

def line(d, pts, fill, width=3, joint="curve"):
    d.line([(M(x), M(y)) for x, y in pts], fill=fill, width=M(width), joint=joint)

def arc(d, cx, cy, rx, ry, start, end, fill, width=5):
    d.arc([M(cx-rx), M(cy-ry), M(cx+rx), M(cy+ry)], start, end, fill=fill, width=M(width))

def soft_ellipse(base, cx, cy, rx, ry, color, alpha, blur=18):
    """柔边椭圆（腮红/阴影/高光）"""
    l = layer()
    dl = ImageDraw.Draw(l)
    dl.ellipse([M(cx-rx), M(cy-ry), M(cx+rx), M(cy+ry)], fill=rgba(color, alpha))
    l = l.filter(ImageFilter.GaussianBlur(M(blur)))
    base.alpha_composite(l)

def paste_rotated(base, patch, pivot, cx, cy, angle, dx=0, dy=0):
    """把 patch 绕自身 pivot(在 512 坐标里) 旋转后贴到 base，pivot 对准 (cx+dx, cy+dy)"""
    if abs(angle) > 0.01:
        patch = patch.rotate(angle, resample=Image.BICUBIC, center=(M(pivot[0]), M(pivot[1])))
    base.alpha_composite(patch, (M(cx - pivot[0] + dx), M(cy - pivot[1] + dy)))

# ---------- 头组（独立图层，支持歪头/俯仰）----------
HEAD_W, HEAD_H = 340, 360
PIVOT = (170, 172)          # 头图层内旋转中心（映射到主坐标的脖子处）

def render_head(p, pal):
    """头图层：本地坐标 = 主坐标 - (86, 28)。pivot 本地 (170,172) 对应主 (256,200)"""
    body, belly, accent, scarf = pal
    dark = shade(body, 0.62)
    l = Image.new("RGBA", (M(HEAD_W), M(HEAD_H)), (0, 0, 0, 0))
    d = ImageDraw.Draw(l)
    OX, OY = 86, 28
    def X(x): return x - OX
    def Y(y): return y - OY

    ear_l = p.get("earL", 0)
    ear_r = p.get("earR", 0)
    ears_down = p.get("earsDown", False)

    # ---- 耳朵（外耳 + 内耳），带小幅旋转/耷拉 ----
    def ear(cx, top_x, top_y, bot_in_x, bot_out_x, by, inner_ins, ang):
        # 以耳根中心为旋转支点的简化处理：直接用 ang 偏移顶点
        tx = top_x + (ang if cx < 256 else -ang)
        pts = [(bot_out_x, by), (tx, top_y), (bot_in_x, by)]
        poly(d, [(x-OX, y-OY) for x, y in pts], fill=body)
        # 内耳
        ix0 = lerp(bot_in_x, tx, 0.30) - OX
        ix1 = lerp(bot_out_x, tx, 0.30) - OX
        itx = tx - OX
        ity = lerp(by, top_y, 0.36) - OY
        iby = by - inner_ins - OY
        poly(d, [(ix0+ (6 if cx<256 else -6), iby), (itx, ity),
                 (ix1+ (-6 if cx<256 else 6), iby)], fill=rgba(accent))
    # 左耳
    ear(200, 176 + ear_l, 58, 226, 138, 132, 26, ear_l + (-18 if ears_down else 0))
    # 右耳
    ear(312, 336 - ear_r, 58, 286, 374, 132, 26, ear_r + (-18 if ears_down else 0))

    # ---- 头（微宽椭圆）----
    ellipse(d, X(256), Y(186), 118, 110, fill=body)
    # 头部体积：左上柔光、右下轻影
    hl = Image.new("RGBA", l.size, (0, 0, 0, 0))
    dh = ImageDraw.Draw(hl)
    dh.ellipse([M(X(150)), M(Y(96)), M(X(246)), M(Y(180))], fill=(255, 255, 255, 46))
    hl = hl.filter(ImageFilter.GaussianBlur(M(22)))
    l.alpha_composite(hl)
    sh = Image.new("RGBA", l.size, (0, 0, 0, 0))
    ds = ImageDraw.Draw(sh)
    ds.ellipse([M(X(214)), M(Y(210)), M(X(360)), M(Y(300))], fill=shade(body, 0.0)[:3] + (34,))
    sh = sh.filter(ImageFilter.GaussianBlur(M(26)))
    # 用正片叠底感的深色
    sh2 = Image.new("RGBA", l.size, (0, 0, 0, 0))
    ds2 = ImageDraw.Draw(sh2)
    ds2.ellipse([M(X(226)), M(Y(224)), M(X(350)), M(Y(292))],
                fill=rgba("#000000", 18))
    sh2 = sh2.filter(ImageFilter.GaussianBlur(M(26)))
    l.alpha_composite(sh2)

    # ---- 额头条纹（3 道，短圆头）----
    for i, x0 in enumerate((238, 256, 274)):
        line(d, [(X(x0), Y(96)), (X(x0 + (x0-256)*0.12), Y(126))],
             fill=shade(body, 0.78), width=7)

    eye_mode = p.get("eyes", "open")
    # ---- 腮红 ----
    soft = Image.new("RGBA", l.size, (0, 0, 0, 0))
    dso = ImageDraw.Draw(soft)
    dso.ellipse([M(X(176)), M(Y(226)), M(X(216)), M(Y(250))], fill=rgba("#FF8FA3", 70))
    dso.ellipse([M(X(296)), M(Y(226)), M(X(336)), M(Y(250))], fill=rgba("#FF8FA3", 70))
    soft = soft.filter(ImageFilter.GaussianBlur(M(6)))
    l.alpha_composite(soft)

    # ---- 眼睛 ----
    INK = "#3A2E30"
    eye_y = Y(198)
    lx, rx_ = X(214), X(298)
    if eye_mode == "open":
        for ex in (lx, rx_):
            ellipse(d, ex, eye_y, 19, 25, fill=rgba(INK))
            ellipse(d, ex-6, eye_y-9, 6.5, 8.5, fill=(255, 255, 255, 255))
            ellipse(d, ex+6, eye_y+8, 3, 3.5, fill=(255, 255, 255, 220))
    elif eye_mode == "wide":
        for ex in (lx, rx_):
            ellipse(d, ex, eye_y, 22, 28, fill=rgba(INK))
            ellipse(d, ex-7, eye_y-10, 7, 9, fill=(255, 255, 255, 255))
    elif eye_mode == "blink":
        for ex in (lx, rx_):
            arc(d, ex, eye_y+2, 20, 12, 200, 340, fill=rgba(INK), width=6)
    elif eye_mode == "happy":                       # ^_^
        for ex in (lx, rx_):
            arc(d, ex, eye_y+6, 20, 16, 200, 340, fill=rgba(INK), width=7)
    elif eye_mode == "closed":                      # 睡眼 ‿‿
        for ex in (lx, rx_):
            arc(d, ex, eye_y-4, 18, 12, 20, 160, fill=rgba(INK), width=6)

    # ---- 口吻部（两瓣奶白）----
    ellipse(d, X(238), Y(238), 25, 19, fill=rgba(belly))
    ellipse(d, X(274), Y(238), 25, 19, fill=rgba(belly))
    # ---- 鼻头 ----
    poly(d, [(X(256)-9, Y(228)-3), (X(256)+9, Y(228)-3), (X(256), Y(238)+4)],
         fill=rgba(accent))
    # ---- 嘴 ----
    mouth = p.get("mouth", "cat")
    my = Y(246)
    if mouth == "cat":
        arc(d, X(246), my+4, 11, 9, 20, 160, fill=rgba(INK), width=4)
        arc(d, X(266), my+4, 11, 9, 20, 160, fill=rgba(INK), width=4)
    elif mouth == "smile":
        arc(d, X(256), my-2, 18, 14, 10, 170, fill=rgba(INK), width=5)
    elif mouth == "open":                           # 开心张嘴
        ellipse(d, X(256), my+8, 17, 15, fill=rgba("#8E3B3E"))
        ellipse(d, X(256), my+16, 11, 7, fill=rgba("#F4818C"))
    elif mouth == "yawn":                           # 打哈欠大开口
        ellipse(d, X(256), my+12, 20, 24, fill=rgba("#7E3540"))
        ellipse(d, X(256), my+24, 13, 10, fill=rgba("#F4818C"))

    # ---- 胡须 ----
    wk = rgba("#C9B39A", 220)
    for s in (-1, 1):
        bx = X(256 + s*40)
        for i, dy in enumerate((-6, 2, 10)):
            line(d, [(bx, Y(236+dy)), (X(256 + s*92), Y(230+dy*1.4 + i*2))],
                 fill=wk, width=2.4)
    return l

# ---------- 超人套装（仅橘猫皮肤）----------
SUI_RED   = "#D32F3E"   # 披风 / 战靴 / 盾牌底
SUI_RED_D = "#A82431"   # 深红褶皱/暗部
SUI_BLUE  = "#2F5FC4"   # 连体战衣袖腿
SUI_BLUE_D= "#244A9B"
SUI_GOLD  = "#F4C542"   # 盾牌描边 / 腰带

def _super_cape(p, sway, lift):
    """单独图层绘制飘动披风。sway 左右摆动量，lift 上掀量(>0 飞起)。返回 RGBA 大图。"""
    l = layer()
    d = ImageDraw.Draw(l)
    ph = p.get("capePhase", 0.0)
    amp = p.get("capeAmp", 1.0)        # 摆幅倍率
    spread_k = p.get("capeSpread", 1.0)
    w2 = math.sin(ph)                       # 二级摆动
    # 领口两端（背后，略宽于身体）
    al, ar = (192, 300), (320, 300)
    # 披风下摆两角：随相位左右飘、随 lift 上掀
    spread = (78 + 26*w2) * spread_k
    hem_y = 452 - 4*w2*amp - lift
    bl = (al[0] - spread + 16*w2*amp, hem_y + 6*math.cos(ph))
    br = (ar[0] + spread + 16*w2*amp, hem_y - 6*math.cos(ph))
    # 上缘（颈后）轻微弧
    top_c = (256, 286 - 6*w2)
    top = []
    for k in range(9):
        u = k / 8
        x = lerp(al[0], ar[0], u)
        y = lerp(al[1], ar[1], u) - 10*math.sin(math.pi*u)*(0.6+0.4*w2)
        top.append((x, y))
    # 左、右外缘（贝塞尔向外鼓）
    left = [cubic(al, (al[0]-spread*0.55, 340), (bl[0]-10, 400), bl, k/8) for k in range(9)]
    right = [cubic(ar, (ar[0]+spread*0.55, 340), (br[0]+10, 400), br, k/8) for k in range(9)]
    # 下摆波浪边
    bot = []
    for k in range(9):
        u = k / 8
        x = lerp(bl[0], br[0], u)
        y = lerp(bl[1], br[1], u) + 16*math.sin(math.pi*u)*(0.7+0.3*w2)
        bot.append((x, y))
    # 闭合：颈上缘(左→右) + 右外缘 + 下摆(右→左) + 左外缘(底→顶)
    outline = top + right[1:] + bot[-2::-1] + left[-1:0:-1]
    poly(d, outline, fill=rgba(SUI_RED))
    # 暗部褶皱（从领口放射的几道深红，随相位错动）
    for k, fx in enumerate((0.30, 0.52, 0.74)):
        sx = lerp(al[0], ar[0], fx)
        ex = lerp(bl[0], br[0], fx) + 10*math.sin(ph + k)
        ey = lerp(bl[1], br[1], fx) - 6
        line(d, [(sx, 300), (sx + 14*math.sin(ph+k), 350), (ex, ey)],
             fill=rgba(SUI_RED_D, 150), width=7)
    # 领口金色细绳
    line(d, [(al[0]+6, 300), (256, 290), (ar[0]-6, 300)], fill=rgba(SUI_GOLD), width=6)
    # 下摆高光线
    line(d, bot, fill=(255, 255, 255, 60), width=4)
    return l

def draw_shield(d, cx, cy, r):
    """胸口金边猫爪盾牌"""
    pts = []
    for k in range(20):
        a = -math.pi/2 + k*math.pi/19
        pts.append((cx + r*math.cos(a), cy - r*0.92 + r*1.02*math.sin(a)))
    # 盾牌：上圆下收尖
    shield = [(cx-r, cy-r*0.8), (cx+r, cy-r*0.8),
              (cx+r*0.92, cy+r*0.15), (cx, cy+r*1.05),
              (cx-r*0.92, cy+r*0.15)]
    poly(d, shield, fill=rgba(SUI_GOLD))
    inner = [(cx-r*0.78, cy-r*0.58), (cx+r*0.78, cy-r*0.58),
             (cx+r*0.70, cy+r*0.10), (cx, cy+r*0.82),
             (cx-r*0.70, cy+r*0.10)]
    poly(d, inner, fill=rgba(SUI_RED))
    # 白色猫爪：掌垫 + 4 趾垫
    paw = (255, 255, 255, 255)
    ellipse(d, cx, cy+r*0.18, r*0.30, r*0.24, fill=paw)
    for k, ox in enumerate((-0.34, -0.12, 0.12, 0.34)):
        ellipse(d, cx + ox*r, cy - r*0.20 - (3 if abs(ox) > 0.2 else 0),
                r*0.115, r*0.14, fill=paw)

# ---------- 整猫 ----------
def render_cat(p, pal):
    body, belly, accent, scarf = pal
    is_super = (body == SKINS["orange"][0])     # 橘猫皮肤 = 超人套装
    l = layer()
    d = ImageDraw.Draw(l)
    GROUND = 468.0

    # ---- 披风（最底层，身后，随帧相位飘动；仅超人）----
    if is_super:
        cape = _super_cape(p, p.get("capeSway", 0), p.get("capeLift", 0))
        l.alpha_composite(cape)

    # ---- 地面软阴影（先占位，最终帧在外面根据腾空高度重画；此处画一个兜底）----
    # ---- 尾巴（身后）：从右臀卷起，圆头粗尾 + 奶白尾尖 + 纹 ----
    wag = p.get("tailWag", 0)
    bx, by = 330, 402
    tipx = 392 + wag
    tipy = 250 - wag*0.6
    # 用多段圆点画粗壮弯曲尾巴
    pts = []
    for i in range(13):
        t = i / 12
        # 贝塞尔：基部(330,402) 控制点(414,392)/(420,300) 尾尖
        x0, y0 = 330, 402
        c1x, c1y = 420, 388
        c2x, c2y = 424 + wag*0.4, 300
        x2, y2 = tipx, tipy
        x = (1-t)**3*x0 + 3*(1-t)**2*t*c1x + 3*(1-t)*t**2*c2x + t**3*x2
        y = (1-t)**3*y0 + 3*(1-t)**2*t*c1y + 3*(1-t)*t**2*c2y + t**3*y2
        pts.append((x, y))
    tailw = 30
    for i, (x, y) in enumerate(pts):
        w = lerp(tailw, 20, i/12)
        ellipse(d, x, y, w, w, fill=body)
    # 尾尖奶白
    ellipse(d, pts[-1][0], pts[-1][1], 21, 21, fill=rgba(belly))
    # 尾纹
    for i in (4, 7, 9):
        x, y = pts[i]
        ellipse(d, x, y, lerp(tailw, 20, i/12)+1, 8, fill=shade(body, 0.8))

    # ---- 身体（梨形：肩 + 臀 两个同色椭圆融合）----
    if is_super:
        # 超人战衣：胸肩红、下肢蓝
        ellipse(d, 256, 300, 84, 74, fill=rgba(SUI_RED))
        ellipse(d, 256, 362, 112, 116, fill=rgba(SUI_BLUE))
        # 红胸甲下摆（让红蓝交界呈 V 形紧身衣感）
        poly(d, [(176, 322), (336, 322), (300, 372), (256, 392), (212, 372)],
             fill=rgba(SUI_RED))
        # 下腹一点奶白毛色露在腰带下（呼应海报）
        ellipse(d, 256, 408, 42, 40, fill=rgba(belly))
        # 战衣暗部
        soft_ellipse(l, 322, 340, 40, 70, "#000000", 26, blur=20)
    else:
        ellipse(d, 256, 300, 84, 74, fill=body)
        ellipse(d, 256, 362, 112, 116, fill=body)
        # 肚皮奶白
        ellipse(d, 256, 372, 68, 88, fill=rgba(belly))
        # 背纹
        for x0 in (188, 214, 240):
            line(d, [(x0, 300), (x0-6, 330)], fill=shade(body, 0.8), width=8)

    # ---- 前爪（奶白）----
    keyboard = p.get("keyboard", False)
    tap = p.get("tapPhase", 0)
    if keyboard:
        # 小笔记本（闭合款）垫在前面
        rrect(d, 168, 404, 344, 446, 10, fill=rgba("#C9CDD4"))
        rrect(d, 168, 396, 344, 414, 8, fill=rgba("#E4E7EC"))
        line(d, [(190, 425), (322, 425)], fill=rgba("#AEB4BE"), width=3)
        for i, s in enumerate((-1, 1)):
            up = (tap if s < 0 else -tap)
            paw_fill = rgba(SUI_RED) if is_super else rgba(belly)
            paw_out = shade(SUI_RED, 0.7) if is_super else shade(body, 0.86)
            # 蓝色袖口
            if is_super:
                ellipse(d, 256 + s*40, 406 + up, 17, 12, fill=rgba(SUI_BLUE_D))
            ellipse(d, 256 + s*40, 420 + up, 24, 18, fill=paw_fill,
                    outline=paw_out, width=2)
    else:
        pawsUp = p.get("pawsUp", False)
        for s in (-1, 1):
            cy = 440
            if is_super:
                if pawsUp:
                    # 举起的红色拳头 + 蓝袖
                    ellipse(d, 256 + s*52, 352, 15, 20, fill=rgba(SUI_BLUE_D))
                    ellipse(d, 256 + s*54, 338, 21, 22, fill=rgba(SUI_RED),
                            outline=shade(SUI_RED, 0.7), width=2)
                else:
                    # 站姿：红手套自然垂在身前
                    ellipse(d, 256 + s*40, 414, 16, 22, fill=rgba(SUI_BLUE_D))
                    ellipse(d, 256 + s*42, cy - 6, 22, 19, fill=rgba(SUI_RED),
                            outline=shade(SUI_RED, 0.72), width=2)
            elif pawsUp:
                ellipse(d, 256 + s*46, 372, 20, 30, fill=rgba(belly),
                        outline=shade(body, 0.86), width=2)
            else:
                ellipse(d, 256 + s*38, cy, 25, 20, fill=rgba(belly),
                        outline=shade(body, 0.88), width=2)
                line(d, [(256+s*38-7, cy-2), (256+s*38-7, cy+8)],
                     fill=rgba("#E7C9B8"), width=2)
                line(d, [(256+s*38+7, cy-2), (256+s*38+7, cy+8)],
                     fill=rgba("#E7C9B8"), width=2)

    # ---- 战靴 / 金腰带 / 猫爪盾（仅超人）----
    if is_super:
        # 金腰带（收窄，落在红蓝交界的腰封位置）
        ellipse(d, 256, 386, 58, 12, fill=rgba(SUI_GOLD))
        # 红色战靴（底部两只）
        ellipse(d, 222, 456, 34, 20, fill=rgba(SUI_RED_D))
        ellipse(d, 290, 456, 34, 20, fill=rgba(SUI_RED_D))
        # 胸口猫爪盾（落在颈圈与腰带之间的红胸甲上）
        draw_shield(d, 256, 330, 38)

    # ---- 围巾：颈环 + 结 + 垂角（超人皮肤改为金色颈圈，不画围巾）----
    if not is_super:
        ellipse(d, 256, 296, 96, 32, fill=rgba(scarf))                 # 颈环
        ellipse(d, 300, 306, 20, 18, fill=shade(scarf, 0.82))          # 结
        # 垂角
        flap = [(300, 312), (338, 322), (330, 388), (306, 372), (292, 330)]
        poly(d, flap, fill=rgba(scarf))
        line(d, [(307, 336), (330, 342)], fill=shade(scarf, 0.75), width=5)
        line(d, [(306, 352), (327, 357)], fill=shade(scarf, 0.75), width=5)
        # 环顶高光
        hl = Image.new("RGBA", l.size, (0, 0, 0, 0))
        dhl = ImageDraw.Draw(hl)
        dhl.ellipse([M(180), M(272), M(300), M(292)], fill=(255, 255, 255, 40))
        hl = hl.filter(ImageFilter.GaussianBlur(M(6)))
        l.alpha_composite(hl)
    else:
        # 超人不单画颈圈：披风领口已有金色细绳，避免与盾牌/腰带叠成"奖杯"
        pass


    # ---- 头 ----
    head = render_head(p, pal)
    paste_rotated(l, head, PIVOT, 256, 200, p.get("headTilt", 0),
                  dx=p.get("headDx", 0), dy=p.get("headDy", 0))

    return l

# ---------- 装饰：Zzz / 问号 / 星星 / 汗滴 ----------
def _font(size):
    for fp in (r"C:\Windows\Fonts\arialbd.ttf", r"C:\Windows\Fonts\segoeui.ttf"):
        if os.path.exists(fp):
            return ImageFont.truetype(fp, M(size))
    return ImageFont.load_default()

def draw_text(base, txt, cx, cy, size, color, alpha=255):
    f = _font(size)
    tmp = Image.new("RGBA", (M(size*len(txt)*1.4), M(size*1.6)), (0, 0, 0, 0))
    dt = ImageDraw.Draw(tmp)
    dt.text((tmp.width/2, tmp.height/2), txt, font=f, fill=rgba(color, alpha), anchor="mm")
    base.alpha_composite(tmp, (int(M(cx)-tmp.width/2), int(M(cy)-tmp.height/2)))

def star(d, cx, cy, r, color, alpha=255):
    pts = []
    for i in range(8):
        a = -math.pi/2 + i*math.pi/4
        rr = r if i % 2 == 0 else r*0.42
        pts.append((M(cx + rr*math.cos(a)), M(cy + rr*math.sin(a))))
    d.polygon(pts, fill=rgba(color, alpha))

# ---------- 单帧 ----------
def render_frame(state, i, n, pal):
    body_c, belly_c, accent_c, scarf_c = pal
    t = i / max(n-1, 1)
    p = {"eyes": "open", "mouth": "cat"}
    air = 0.0                 # 腾空 dy（负=向上）
    tilt = 0.0
    sx = sy = 1.0
    shadow_s = 1.0
    shadow_a = 1.0
    # 披风默认参数（轻柔持续飘动）；各状态再覆盖
    p["capePhase"] = t * 2 * math.pi
    p["capeSway"] = 0.0
    p["capeLift"] = 0.0

    if state == "breathing":
        ph = math.sin(t*2*math.pi)
        sy = 1.0 + 0.028*ph
        sx = 1.0 - 0.016*ph
        p["headDy"] = -2.2*ph
        p["tailWag"] = 7*math.sin(t*2*math.pi)
        p["capeAmp"] = 0.9
        p["capeLift"] = 6*ph
        if i == 6:
            p["eyes"] = "blink"
    elif state == "keyboard":
        ph = math.sin(t*2*math.pi)
        p["keyboard"] = True
        p["tapPhase"] = 8*ph
        p["headDy"] = 3*abs(ph)
        p["eyes"] = "open"
        p["tailWag"] = 14*math.sin(t*2*math.pi)
        p["capeAmp"] = 0.7
        p["capeLift"] = 3*ph
    elif state == "yawn":
        # 0-1 准备 -> 2-4 大哈欠 -> 5 回正
        k = [0, 0.35, 1.0, 1.0, 0.5, 0][i]
        p["headDy"] = -8*k
        p["eyes"] = "closed" if k > 0.2 else "open"
        p["mouth"] = "yawn" if k > 0.2 else "cat"
        p["tailWag"] = 4
        p["capeAmp"] = 0.8
        p["capeLift"] = 8*k
    elif state == "curlSleep":
        ph = math.sin(t*2*math.pi)
        sy = 0.94 + 0.015*ph
        sx = 1.03 - 0.01*ph
        p["headDy"] = 20 + 2*ph
        p["headTilt"] = 7
        p["eyes"] = "closed"
        p["mouth"] = "cat"
        p["tailWag"] = 2
        # 睡觉时披风松弛垂落、在身侧铺开，几乎不动
        p["capePhase"] = t * 2 * math.pi * 0.5
        p["capeAmp"] = 0.35
        p["capeSpread"] = 1.35
        p["capeLift"] = -14
    elif state == "drag":
        ph = math.sin(t*2*math.pi)
        tilt = 5*ph
        p["earsDown"] = True
        p["pawsUp"] = True
        p["eyes"] = "wide"
        p["mouth"] = "smile" if i in (2, 5) else "cat"
        p["headTilt"] = -4*ph
        p["tailWag"] = -10 + 6*ph
        # 被拎起：披风剧烈摆动、上掀
        p["capeAmp"] = 1.7
        p["capeLift"] = 26 + 22*ph
    elif state == "confused":
        # 前 2 帧静止，中间左右歪头，结尾回正
        seq = [0, 0, -12, 12, -12, 12, 0, 0]
        p["headTilt"] = seq[i]
        p["eyes"] = "open"
        p["mouth"] = "cat"
        p["tailWag"] = 5*math.sin(t*2*math.pi)
        p["capeAmp"] = 1.0
        p["capeLift"] = 6*math.sin(t*2*math.pi)
    elif state == "celebrate":
        # 跳跃：起-腾空顶点-落，循环
        jump = max(0, math.sin(t*2*math.pi))
        air = -52*jump
        shadow_s = 1.0 - 0.28*jump
        shadow_a = 1.0 - 0.45*jump
        tilt = 8*math.sin(t*2*math.pi)
        p["eyes"] = "happy"
        p["mouth"] = "open"
        p["earsDown"] = False
        p["earL"] = 8*math.sin(t*4*math.pi)
        p["earR"] = 8*math.sin(t*4*math.pi)
        p["pawsUp"] = jump > 0.35
        p["tailWag"] = 22*math.sin(t*2*math.pi)
        p["headDy"] = -2
        # 腾空越高，披风越向后上方翻飞
        p["capeAmp"] = 1.35
        p["capeLift"] = 30 + 95*jump
        p["capeSpread"] = 1.15 + 0.25*jump
    elif state == "happy":
        jump = max(0, math.sin(t*2*math.pi))
        air = -34*jump
        shadow_s = 1.0 - 0.16*jump
        shadow_a = 1.0 - 0.3*jump
        p["eyes"] = "happy"
        p["mouth"] = "open" if jump > 0.2 else "smile"
        p["earL"] = 6*math.sin(t*4*math.pi)
        p["earR"] = 6*math.sin(t*4*math.pi)
        p["tailWag"] = 16*math.sin(t*2*math.pi)
        p["capeAmp"] = 1.2
        p["capeLift"] = 18 + 60*jump

    cat = render_cat(p, pal)

    # 整体：缩放（绕地面锚点）+ 腾空位移 + 倾斜
    if abs(sx-1) > 0.001 or abs(sy-1) > 0.001 or abs(tilt) > 0.01:
        nw, nh = int(S*sx), int(S*sy)
        cat = cat.resize((nw, nh), Image.BICUBIC)
        canvas = layer()
        ox = int(M(256) - nw*0.5)
        oy = int(M(470)*sy - nh + M(470)*(1-sy))  # 锚定底边
        # 简化：以地面 GROUND=468 为锚
        oy = int(M(468) - nh*468/512)
        canvas.alpha_composite(cat, (ox, oy))
        cat = canvas
        if abs(tilt) > 0.01:
            cat = cat.rotate(tilt, resample=Image.BICUBIC, center=(M(256), M(430)))

    frame = layer()
    # 地面阴影
    sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    dsh = ImageDraw.Draw(sh)
    dsh.ellipse([M(256-112*shadow_s), M(452), M(256+112*shadow_s), M(486)],
                fill=(60, 45, 40, int(90*shadow_a)))
    sh = sh.filter(ImageFilter.GaussianBlur(M(10)))
    frame.alpha_composite(sh)
    # 贴猫（含腾空）
    frame.alpha_composite(cat, (0, int(M(air))))

    d = ImageDraw.Draw(frame)
    # 状态装饰
    if state == "curlSleep":
        ph = (i / n)
        for k, ch in enumerate(("Z", "z", "z")):
            yy = 150 - k*34 - 8*math.sin((t+k*0.33)*2*math.pi)
            xx = 320 + k*20
            a = int(210*(0.55 + 0.45*math.sin((t*2*math.pi + k) )))
            draw_text(frame, ch, xx, yy, 34 - k*8, "#7E8CA3", max(a, 90))
    elif state == "confused":
        bob = 10*math.sin(t*2*math.pi)
        draw_text(frame, "?", 372, 112 + bob, 76, "#E0612F", 255)
    elif state == "drag":
        # 汗滴
        sx0, sy0 = 330, 150 + 6*math.sin(t*2*math.pi)
        ddrop = ImageDraw.Draw(frame)
        ddrop.ellipse([M(sx0-8), M(sy0-6), M(sx0+8), M(sy0+12)], fill=rgba("#7FB6E8", 230))
        ddrop.polygon([(M(sx0), M(sy0-16)), (M(sx0-7), M(sy0-2)), (M(sx0+7), M(sy0-2))],
                      fill=rgba("#7FB6E8", 230))
    elif state == "celebrate":
        for k, (stx, sty, col) in enumerate(((120, 150, "#FFD85C"), (392, 120, "#FF8FA3"),
                                             (150, 300, "#7FC8FF"), (386, 300, "#FFD85C"))):
            tw = 0.5 + 0.5*math.sin(t*4*math.pi + k)
            star(d, stx, sty + 6*math.sin(t*2*math.pi+k), 16+6*tw, col, int(160+95*tw))

    # 降采样
    frame = frame.resize((CELL, CELL), Image.LANCZOS)
    return frame

# ---------- 一个状态：拼成横向 sheet ----------
def render_sheet(state, pal):
    n, _ms = STATES[state]
    sheet = Image.new("RGBA", (CELL*n, CELL), (0, 0, 0, 0))
    for i in range(n):
        sheet.alpha_composite(render_frame(state, i, n, pal), (CELL*i, 0))
    return sheet

def quantize_save(img, path, colors=128):
    """扁平卡通风：自适应调色板量化，显著压缩体积"""
    img.save(path)  # 先存无损 RGBA 备份观感
    q = img.convert("RGBA").quantize(colors=colors, method=Image.FASTOCTREE, dither=Image.Dither.NONE)
    q.save(path, optimize=True)

def main():
    os.makedirs(OUT, exist_ok=True)
    manifest = []
    only = os.environ.get("ONLY_SKIN", "").strip()   # 仅重生成某皮肤
    for skin_id, pal in SKINS.items():
        if only and skin_id != only:
            continue
        sd = os.path.join(OUT, skin_id)
        os.makedirs(sd, exist_ok=True)
        for state, (n, ms) in STATES.items():
            sheet = render_sheet(state, pal)
            p = os.path.join(sd, state + ".png")
            quantize_save(sheet, p)
            manifest.append((skin_id, state, n, ms, os.path.getsize(p)))
        # 预览联系表
        contact = Image.new("RGBA", (CELL*4, CELL*2 + 40), (245, 246, 248, 255))
        for k, state in enumerate(STATES):
            st = Image.open(os.path.join(sd, state + ".png")).convert("RGBA")
            first = st.crop((0, 0, CELL, CELL))
            r, c = divmod(k, 4)
            contact.alpha_composite(first, (CELL*c, CELL*r))
        contact = contact.convert("RGB")
        contact.save(os.path.join(OUT, "contact_%s.png" % skin_id))
    total = sum(m[4] for m in manifest)
    print("skin,state,frames,frameMs,bytes")
    for m in manifest:
        print("%s,%s,%d,%d,%d" % m)
    print("TOTAL_BYTES=%d  (%.2f MB)" % (total, total/1048576))

if __name__ == "__main__":
    from PIL import ImageFilter
    main()
