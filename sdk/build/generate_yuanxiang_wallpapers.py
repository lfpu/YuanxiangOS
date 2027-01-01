"""Convert original v0.4 wallpaper previews into bounded native resources."""
from pathlib import Path
from hashlib import sha256
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
WIDTH, HEIGHT = 1440, 900
OUTPUT = ROOT / 'kernel/graphics/yuanxiang_wallpapers.h'


def main():
    lines = ['// Generated from original Yuanxiang v0.4 wallpaper resources.',
             '#ifndef YUANXIANGOS_YUANXIANG_WALLPAPERS_H',
             '#define YUANXIANGOS_YUANXIANG_WALLPAPERS_H',
             '#include <stdint.h>',
             'namespace YuanxiangOS::BrandAssets {',
             f'inline constexpr int WallpaperWidth = {WIDTH};',
             f'inline constexpr int WallpaperHeight = {HEIGHT};']
    for name, symbol in [('rice-paper', 'RicePaper'), ('ink-night', 'InkNight')]:
        source = ROOT / f'yuanxiang_v04/previews/wallpaper-{name}.png'
        with Image.open(source) as original:
            image = original.convert('RGB').resize((WIDTH, HEIGHT), Image.Resampling.LANCZOS)
            pixels = [(r << 16) | (g << 8) | b for r, g, b in image.getdata()]
        lines.append(f'// Source SHA256: {sha256(source.read_bytes()).hexdigest()}')
        lines.append(f'inline constexpr uint32_t Wallpaper{symbol}[] = {{')
        for start in range(0, len(pixels), 12):
            lines.append('    ' + ', '.join(f'0x{p:06x}u' for p in pixels[start:start + 12]) + ',')
        lines.append('};')
    lines.extend(['} // namespace YuanxiangOS::BrandAssets', '#endif', ''])
    OUTPUT.write_text('\n'.join(lines), encoding='ascii')
    print(f'Generated two {WIDTH}x{HEIGHT} wallpaper assets; {WIDTH * HEIGHT * 8} bytes native storage')


if __name__ == '__main__':
    main()
