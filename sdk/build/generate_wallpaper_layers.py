"""Rasterize the original Song wallpaper paths into antialiased alpha masks.
Uses only Pillow, already required by the existing wallpaper asset generator.
"""
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
W, H, SCALE = 1536, 960, 3
PAD_X, PAD_Y = 48, 30


def quadratic(start, segments):
    points = [start]
    for control, end in segments:
        x, y = points[-1]
        for i in range(1, 129):
            t = i / 128
            u = 1 - t
            points.append((u*u*x + 2*u*t*control[0] + t*t*end[0],
                           u*u*y + 2*u*t*control[1] + t*t*end[1]))
    return points


def transform(points):
    return [((x + PAD_X)*SCALE, (y + PAD_Y)*SCALE) for x, y in points]


def mountain(start, segments):
    im = Image.new('L', (W*SCALE, H*SCALE))
    points = quadratic(start, segments)
    points.extend([(points[-1][0], H), (start[0], H)])
    ImageDraw.Draw(im).polygon(transform(points), fill=255)
    return im.resize((W, H), Image.Resampling.LANCZOS)


def rivers():
    im = Image.new('L', (W*SCALE, H*SCALE))
    draw = ImageDraw.Draw(im)
    first = quadratic((-60, 815), [((360, 650), (700, 760)), ((1020, 860), (1520, 675))])
    second = quadratic((-60, 850), [((390, 693), (720, 800)), ((1050, 904), (1520, 730))])
    draw.line(transform(first), fill=255, width=5)
    draw.line(transform(second), fill=157, width=3)
    return im.resize((W, H), Image.Resampling.LANCZOS)


def bamboo():
    im = Image.new('L', (W*SCALE, H*SCALE))
    draw = ImageDraw.Draw(im)
    stem = quadratic((1250, 740), [((1323, 550), (1375, 405))])
    draw.line(transform(stem), fill=255, width=2*SCALE)
    leaves = [
        ((1308,600), [((1259,560),(1220,555)), ((1249,588),(1308,600))]),
        ((1338,532), [((1380,491),(1427,480)), ((1404,522),(1338,532))]),
        ((1288,668), [((1235,635),(1198,647)), ((1239,683),(1288,668))]),
        ((1360,450), [((1397,412),(1440,409)), ((1401,447),(1360,450))]),
    ]
    for start, curves in leaves:
        draw.polygon(transform(quadratic(start, curves)), fill=255)
    return im.resize((W,H), Image.Resampling.LANCZOS)


def main():
    masks = {
        'FarMountain': mountain((-80,640), [((250,530),(390,450)), ((570,330),(715,493)), ((895,645),(1130,390)), ((1270,310),(1520,495))]),
        'NearMountain': mountain((-60,755), [((330,555),(570,690)), ((830,745),(1060,540)), ((1320,410),(1510,610))]),
        'River': rivers(),
        'Bamboo': bamboo(),
    }
    out = ROOT / 'kernel/graphics/wallpaper_layers.h'
    with out.open('w', encoding='ascii') as f:
        f.write('// Generated alpha masks from the original v0.4 wallpaper prototype.\n#pragma once\n#include <stdint.h>\nnamespace YuanxiangOS::BrandAssets {\n')
        f.write(f'inline constexpr int LayerWidth={W}, LayerHeight={H}, LayerPadX={PAD_X}, LayerPadY={PAD_Y};\n')
        for name, mask in masks.items():
            data = mask.tobytes()
            f.write('inline constexpr uint8_t '+name+'Mask[] = {\n')
            for i in range(0,len(data),32):
                f.write('    '+','.join(str(v) for v in data[i:i+32])+',\n')
            f.write('};\n')
            print(name, mask.size, mask.getbbox())
        f.write('}\n')
    print('Native alpha mask storage:', W*H*len(masks), 'bytes')


if __name__ == '__main__':
    main()
