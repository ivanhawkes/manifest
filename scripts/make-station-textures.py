#!/usr/bin/env python3
# Writes the stations' textures into the art source tree (docs/art-standards.md):
#
#   python3 scripts/make-station-textures.py
#
# Each tiles, and its material (art/source/materials/stations) says how many metres a tile covers, so
# everything on it has a size a pilot knows (docs/client.md, "The helm"). On the decks: bays of 16 m,
# each a tone of its own, which carry at 500 m; plates of 4 m by 2 m; and hatches of 1.2 m by 0.8 m. On
# the walls: storeys of 4 m, windows of 1.2 m by 0.9 m and doors of 1 m by 2.1 m. On a pad: squares of
# 1 m, with a heavier line each 4 m. Along a drop: stripes, with a lamp each 8 m.
#
# The stations' stand-ins until the art repository's (decision D-119). The seed is fixed: the same
# script makes the same files.
import os
import struct
import zlib

import numpy as np

OUT = os.path.join(
    os.path.dirname(os.path.abspath(__file__)), '..', 'art', 'source', 'textures', 'stations')
RANDOM = np.random.default_rng(107)


class Canvas:
	# A square tile of sRGB colour, in metres from its first corner; what crosses an edge wraps.
	def __init__(self, metres, pixels, colour):
		self.scale = pixels / metres
		self.pixels = np.full((pixels, pixels, 3), colour, dtype=float)

	def span(self, start, size):
		first = round(start * self.scale)
		return np.arange(first, first + max(1, round(size * self.scale))) % len(self.pixels)

	def fill(self, x, y, width, height, colour):
		self.pixels[np.ix_(self.span(y, height), self.span(x, width))] = colour

	def tint(self, x, y, width, height, by):
		self.pixels[np.ix_(self.span(y, height), self.span(x, width))] *= by

	def frame(self, x, y, width, height, line, colour):
		self.fill(x, y, width, line, colour)
		self.fill(x, y + height - line, width, line, colour)
		self.fill(x, y, line, height, colour)
		self.fill(x + width - line, y, line, height, colour)

	def disc(self, x, y, radius, colour):
		size = len(self.pixels)
		at = (np.arange(size) + 0.5) / self.scale
		extent = size / self.scale
		across = (at - x + extent / 2) % extent - extent / 2
		along = (at - y + extent / 2) % extent - extent / 2
		self.pixels[across[None, :]**2 + along[:, None]**2 <= radius**2] = colour

	def write(self, name):
		size = len(self.pixels)
		rows = np.clip(np.rint(self.pixels), 0, 255).astype(np.uint8)
		data = b''.join(b'\0' + row.tobytes() for row in rows)

		def chunk(kind, body):
			return (struct.pack('>I', len(body)) + kind + body +
			        struct.pack('>I', zlib.crc32(kind + body) & 0xffffffff))

		folder = os.path.join(OUT, name.rsplit('-', 1)[0])
		os.makedirs(folder, exist_ok=True)
		with open(os.path.join(folder, name + '.png'), 'wb') as file:
			file.write(
			    b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 2, 0, 0, 0)) +
			    chunk(b'IDAT', zlib.compress(data, 9)) + chunk(b'IEND', b''))


SEAM = (70, 72, 78)
YELLOW = (206, 164, 52)


def deck():
	canvas = Canvas(32, 2048, (150, 153, 160))
	for row in range(16):
		for column in range(8):
			x, y = column * 4 + 2 * (row % 2), row * 2
			canvas.tint(x, y, 4, 2, RANDOM.uniform(0.94, 1.05) * (0.82 if RANDOM.random() < 0.07 else 1))
			canvas.fill(x, y, 4, 0.04, SEAM)
			canvas.fill(x, y, 0.04, 2, SEAM)
	for (x, y), tone in {(0, 0): 1.1, (16, 0): 0.84, (0, 16): 0.78, (16, 16): 1.02}.items():
		canvas.tint(x, y, 16, 16, tone)
	for x in range(0, 32, 4):
		for y in range(0, 32, 4):
			canvas.disc(x + 1, y + 1, 0.1, (60, 62, 66))
	for x, y in ((5.4, 4.6), (25.2, 10.6), (10.6, 22.6), (21.2, 28.6)):
		canvas.fill(x, y, 1.2, 0.8, (112, 116, 124))
		canvas.frame(x, y, 1.2, 0.8, 0.08, YELLOW)
		canvas.fill(x + 0.45, y + 0.36, 0.3, 0.08, SEAM)
	for at in (0, 16):
		canvas.fill(at - 0.2, 0, 0.4, 32, (58, 60, 66))
		canvas.fill(0, at - 0.2, 32, 0.4, (58, 60, 66))
	canvas.write('station-deck-color')


def wall():
	# The image's first row is the wall's lowest: the program reads height as it rises.
	colour = Canvas(32, 2048, (158, 160, 164))
	glow = Canvas(32, 1024, (0, 0, 0))
	for storey in range(8):
		y = storey * 4
		for column in range(4):
			colour.tint(column * 8, y, 8, 4, RANDOM.uniform(0.86, 1.06))
			colour.fill(column * 8, y, 0.08, 4, SEAM)
		if storey % 3 == 2:
			for x in (3, 19):
				colour.fill(x, y + 0.2, 1, 2.1, (96, 102, 112))
				colour.frame(x - 0.1, y + 0.1, 1.2, 2.3, 0.1, YELLOW)
				glow.fill(x + 0.3, y + 2.6, 0.4, 0.15, (255, 226, 180))
		else:
			for x in np.arange(1, 32, 2):
				colour.fill(x - 0.1, y + 1.3, 1.4, 1.1, SEAM)
				colour.fill(x, y + 1.4, 1.2, 0.9, (30, 34, 42))
				if RANDOM.random() < 0.6:
					warmth = RANDOM.uniform(0.7, 1)
					glow.fill(x, y + 1.4, 1.2, 0.9, (255 * warmth, 216 * warmth, 160 * warmth))
		colour.fill(0, y - 0.1, 32, 0.2, SEAM)
	colour.write('station-wall-color')
	glow.write('station-wall-emissive')


def pad():
	canvas = Canvas(8, 1024, (74, 77, 84))
	canvas.tint(0, 0, 4, 4, 1.12)
	canvas.tint(4, 4, 4, 4, 1.12)
	for at in range(8):
		line = 0.1 if at % 4 == 0 else 0.03
		canvas.fill(at - line / 2, 0, line, 8, (128, 132, 140))
		canvas.fill(0, at - line / 2, 8, line, (128, 132, 140))
	canvas.write('station-pad-color')


def edge():
	colour = Canvas(8, 512, YELLOW)
	at = (np.arange(512) + 0.5) / colour.scale
	colour.pixels[(at[None, :] + at[:, None]) % 2 < 1] = (38, 38, 40)
	glow = Canvas(8, 512, (0, 0, 0))
	for canvas, lamp in ((colour, (230, 230, 230)), (glow, (255, 255, 255))):
		canvas.disc(0, 0, 0.3, lamp)
	colour.write('station-edge-color')
	glow.write('station-edge-emissive')


deck()
wall()
pad()
edge()
