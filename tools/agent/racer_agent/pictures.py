"""Pictures: the game's PPM frames as PNG, and a drawn map of the course. Standard library only."""
from __future__ import annotations

import math
import re
import struct
import zlib

BACKGROUND = (16, 18, 24)
ROAD = (74, 80, 96)
LINE = (150, 160, 180)
PLAYER = (80, 220, 255)
RIVAL = (255, 176, 64)
WRECK = (220, 70, 70)
FINISH = (240, 240, 240)


def read_ppm(data):
    """(width, height, rgb bytes) of a binary P6 picture."""
    header = re.match(rb'P6\s+(\d+)\s+(\d+)\s+255\s', data[:64])
    if not header:
        raise ValueError('not a P6 picture')
    width, height = int(header[1]), int(header[2])
    pixels = data[header.end():]
    if not (0 < width <= 8192 and 0 < height <= 8192) or len(pixels) != width * height * 3:
        raise ValueError('the picture has the wrong size')
    return width, height, pixels


def crop(width, height, pixels, left, top, right, bottom):
    """A part of the picture; the four edges are shares of 1."""
    x0, y0 = min(width - 1, int(left * width)), min(height - 1, int(top * height))
    x1, y1 = max(x0 + 1, min(width, round(right * width))), max(y0 + 1, min(height, round(bottom * height)))
    return x1 - x0, y1 - y0, b''.join(pixels[(y * width + x0) * 3:(y * width + x1) * 3] for y in range(y0, y1))


def png(width, height, pixels, level=6):
    """RGB bytes as a PNG, each row stored as the difference to the one above."""
    stride = width * 3
    rows = bytearray()
    above = bytes(stride)
    for y in range(height):
        row = pixels[y * stride:(y + 1) * stride]
        # "Up" filter through big integers: byte-wise subtraction without a Python loop.
        mask = int.from_bytes(b'\x80' * stride, 'big')
        a, b = int.from_bytes(row, 'big'), int.from_bytes(above, 'big')
        difference = ((a | mask) - (b & ~mask)) ^ ((a ^ ~b) & mask)
        rows += b'\x02' + (difference & ((1 << (8 * stride)) - 1)).to_bytes(stride, 'big')
        above = row

    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)) + \
        chunk(b'IDAT', zlib.compress(bytes(rows), level)) + chunk(b'IEND', b'')


class Canvas:
    def __init__(self, width, height, colour=BACKGROUND):
        self.width, self.height = width, height
        self.pixels = bytearray(bytes(colour) * (width * height))

    def dot(self, x, y, radius, colour):
        for py in range(max(0, int(y - radius)), min(self.height, int(y + radius) + 2)):
            reach = radius * radius - (py - y) ** 2
            if reach < 0:
                continue
            half = math.sqrt(reach)
            left, right = max(0, math.ceil(x - half)), min(self.width - 1, math.floor(x + half))
            if right >= left:
                at = (py * self.width + left) * 3
                self.pixels[at:at + (right - left + 1) * 3] = bytes(colour) * (right - left + 1)

    def stroke(self, a, b, radius, colour):
        steps = max(1, int(math.hypot(b[0] - a[0], b[1] - a[1]) / max(0.7, radius * 0.6)))
        for i in range(steps + 1):
            t = i / steps
            self.dot(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, radius, colour)

    def png(self):
        return png(self.width, self.height, bytes(self.pixels))


def course_map(line, pods=(), size=640):
    """The racing line from above (x to the right, z up), with the pods on it.

    line: the hooks' line file. pods: (x, z, kind) with kind player, rival or wreck."""
    nodes = line['nodes']
    xs, zs = [n[0] for n in nodes], [n[2] for n in nodes]
    span = max(max(xs) - min(xs), max(zs) - min(zs), 1.0)
    margin = 28
    scale = (size - 2 * margin) / span
    ox = margin + (size - 2 * margin - (max(xs) - min(xs)) * scale) / 2
    oz = margin + (size - 2 * margin - (max(zs) - min(zs)) * scale) / 2
    place = lambda x, z: (ox + (x - min(xs)) * scale, size - (oz + (z - min(zs)) * scale))
    canvas = Canvas(size, size)
    legs = [(n, nodes[k]) for n in nodes for k in n[7] if 0 <= k < len(nodes)]
    for a, b in legs:
        canvas.stroke(place(a[0], a[2]), place(b[0], b[2]), max(3.0, (a[3] + a[4]) / 2 * scale), ROAD)
    for a, b in legs:
        canvas.stroke(place(a[0], a[2]), place(b[0], b[2]), 1.0, LINE)
    start = place(nodes[0][0], nodes[0][2])
    canvas.dot(*start, 7, FINISH)
    canvas.dot(*start, 4, BACKGROUND)
    colours = {'player': PLAYER, 'rival': RIVAL, 'wreck': WRECK}
    for x, z, kind in sorted(pods, key=lambda p: p[2] == 'player'):
        canvas.dot(*place(x, z), 7 if kind == 'player' else 5, colours[kind])
    return canvas.png()
