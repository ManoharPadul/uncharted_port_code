"""Decode bounded packed GPU snapshots offline; never access the running game."""
import argparse
import json
import re
from pathlib import Path
from PIL import Image, ImageDraw, ImageStat


def decode(metadata):
    text = metadata.read_text()
    fmt, width, height = re.search(r'\n(\w+) (\d+)x(\d+) mip=', text).groups()
    width, height = int(width), int(height)
    if not 0 < width * height <= 16 * 1024 * 1024:
        raise ValueError('snapshot extent outside offline decoder limit')
    data = metadata.with_suffix('.bin').read_bytes()
    if fmt.startswith('Bc1'):
        image = Image.frombytes('RGBA', (width, height), data, 'bcn', 1)
    elif fmt.startswith('Bc4'):
        image = Image.frombytes('L', (width, height), data, 'bcn', 4).convert('RGBA')
    elif fmt.startswith('Bc5'):
        image = Image.frombytes('RGB', (width, height), data, 'bcn', 5).convert('RGBA')
    elif fmt == 'R8G8B8A8Unorm':
        image = Image.frombytes('RGBA', (width, height), data)
    else:
        raise ValueError(f'unsupported snapshot format {fmt}')
    address = re.search(r'guest=([0-9a-f]+)', text).group(1)
    rgb = image.convert('RGB')
    histogram = rgb.convert('L').histogram()
    summary = dict(file=metadata.name, address=address, format=fmt,
                   size=[width, height], mean_rgb=ImageStat.Stat(rgb).mean,
                   near_black_fraction=sum(histogram[:5]) / (width * height),
                   extrema=rgb.getextrema(), zero_bytes=data.count(0) / len(data))
    return image, summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--session', required=True)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    summaries, thumbnails = [], []
    for path in sorted(args.directory.glob(f'gpu_{args.session}_*_image_*.txt')):
        image, summary = decode(path)
        summaries.append(summary)
        image.save(args.output / (path.stem + '.png'))
        tile = Image.new('RGB', (540, 310), '#333333')
        image.thumbnail((512, 256))
        tile.paste(image.convert('RGB'), (12, 42))
        draw = ImageDraw.Draw(tile)
        draw.text((12, 8), f"{summary['address']} {summary['format']}", fill='white')
        draw.text((12, 24), f"{summary['size']} black={summary['near_black_fraction']:.3f}", fill='white')
        thumbnails.append(tile)
        print(json.dumps(summary))
    if thumbnails:
        sheet = Image.new('RGB', (1080, 310 * ((len(thumbnails) + 1) // 2)), '#222222')
        for i, tile in enumerate(thumbnails):
            sheet.paste(tile, ((i % 2) * 540, (i // 2) * 310))
        sheet.save(args.output / 'contact.png')
    (args.output / 'summary.json').write_text(json.dumps(summaries, indent=2))


if __name__ == '__main__':
    main()
