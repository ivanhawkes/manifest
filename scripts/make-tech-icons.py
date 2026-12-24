#!/usr/bin/env python3
# Draws the tech trees' pictures, a start and a full one an item (docs/client.md, "The tech trees' icons"):
#
#   python3 scripts/make-tech-icons.py [contact sheets' folder]
#
# into mods/manifest/ui/manifest/icons. It needs Pillow, which the shell has, and Inkscape on the PATH, which it
# has not; the pictures are committed, so a build needs neither. The same script with the same Inkscape and Pillow
# makes the same files. Given a folder it also writes contact sheets there, to judge the set by.
#
# An item is a function of its tones and of whether it is full, under its ID and its family's accent. It draws on
# 96 x 96 units, y down, lit from the upper left, within a margin of 5, each part edged by LINE.
import itertools
import math
import os
import re
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw, ImageFont

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'mods', 'manifest', 'ui', 'manifest', 'icons')
SIZE = 96
SCALE = 4  # drawn this many times larger, and brought down
COLUMNS = 12
COLOURS = 64  # a picture's palette
LINE = 3
MARGIN = 2  # clear about every picture
PITCH = 128  # between the pictures as they are drawn, so that one drawn past its edge is caught

# Catppuccin Mocha's, as the screens' (manifest.rcss).
BASE, CRUST, DARK = '#1e1e2e', '#11111b', '#313244'
STEEL = ('#cdd6f4', '#9399b2', '#585b70')
ACCENTS = {
	'defence': '#f38ba8',
	'stores': '#a6e3a1',
	'drive': '#89b4fa',
	'sensors': '#cba6f7',
	'farming': '#94e2d5',
	'industry': '#fab387',
	'power': '#74c7ec',
	'compute': '#f5c2e7',
	'yards': '#b4befe',
}
GOLD = ('#fff6dc', '#f9d776', '#c4953a')  # the theme's yellow, deepened to stand off the pale accents

ICONS = {}


def icon(name, family):
	def register(draw):
		ICONS[name] = (family, draw)
		return draw

	return register


def mix(colour, other, share):
	pair = [[int(c[i : i + 2], 16) for i in (1, 3, 5)] for c in (colour, other)]
	return '#' + ''.join(f'{round(a + (b - a) * share):02x}' for a, b in zip(*pair))


def tones(accent):
	return mix(accent, '#ffffff', 0.5), accent, mix(accent, BASE, 0.45)


# --- Marks: SVG text, joined by the items' functions.


def n(value):
	return f'{value:.2f}'.rstrip('0').rstrip('.')


def points(at):
	return 'M' + 'L'.join(f'{n(x)},{n(y)}' for x, y in at) + 'Z'


def path(d, fill, edge=LINE):
	return f'<path d="{d}" fill="{fill}" stroke="{CRUST}" stroke-width="{edge}" stroke-linejoin="round"/>'


def flat(d, fill):
	return f'<path d="{d}" fill="{fill}"/>'


def poly(at, fill, edge=LINE):
	return path(points(at), fill, edge)


def box(x, y, w, h, r=0):
	if r == 0:
		return points([(x, y), (x + w, y), (x + w, y + h), (x, y + h)])
	return (
		f'M{n(x + r)},{n(y)}h{n(w - 2 * r)}a{r},{r} 0 0 1 {r},{r}v{n(h - 2 * r)}a{r},{r} 0 0 1 -{r},{r}'
		f'h-{n(w - 2 * r)}a{r},{r} 0 0 1 -{r},-{r}v-{n(h - 2 * r)}a{r},{r} 0 0 1 {r},-{r}Z'
	)


def rect(x, y, w, h, fill, r=0, edge=LINE):
	return path(box(x, y, w, h, r), fill, edge)


def round_(x, y, rx, ry=None):
	ry = ry or rx
	return f'M{n(x - rx)},{n(y)}a{n(rx)},{n(ry)} 0 1 1 {n(2 * rx)},0a{n(rx)},{n(ry)} 0 1 1 -{n(2 * rx)},0Z'


def disc(x, y, r, fill, edge=LINE):
	return path(round_(x, y, r), fill, edge)


def placed(d, x, y, scale):
	# A path written about 0, 0, of points alone (M, L, Q, C and Z), scaled and set down.
	return re.sub(
		r'(-?[\d.]+),(-?[\d.]+)', lambda at: f'{n(x + scale * float(at[1]))},{n(y + scale * float(at[2]))}', d
	)


def stroke(d, colour, width=4, dash=None, edge=LINE):
	style = 'fill="none" stroke-linecap="round" stroke-linejoin="round"'
	dashes = f' stroke-dasharray="{dash}"' if dash else ''
	casing = f'<path d="{d}" {style} stroke="{CRUST}" stroke-width="{width + edge}"{dashes}/>' if edge else ''
	return casing + f'<path d="{d}" {style} stroke="{colour}" stroke-width="{width}"{dashes}/>'


def at_angle(x, y, r, degrees):
	return x + r * math.cos(math.radians(degrees)), y + r * math.sin(math.radians(degrees))


def arc(x, y, r, start, end):
	(x0, y0), (x1, y1) = at_angle(x, y, r, start), at_angle(x, y, r, end)
	return f'M{n(x0)},{n(y0)}A{r},{r} 0 {int(end - start > 180)} 1 {n(x1)},{n(y1)}'


def turn(degrees, x, y, *parts):
	return f'<g transform="rotate({degrees} {x} {y})">' + ''.join(parts) + '</g>'


def move(x, y, *parts):
	return f'<g transform="translate({n(x)} {n(y)})">' + ''.join(parts) + '</g>'


def flip(*parts):
	return '<g transform="translate(96 0) scale(-1 1)">' + ''.join(parts) + '</g>'


def halves(left, x, light, shade):
	# A shape and its mirror about x: its left half lit, its right in shade.
	right = [(2 * x - a, b) for a, b in left]
	return flat(points(left), light) + flat(points(right), shade) + path(points(left + right[::-1]), 'none')


# --- Motifs, each at a place and a size.


def cube(x, y, s, t):
	w = s * 0.87
	return (
		poly([(x, y - s), (x + w, y - s / 2), (x, y), (x - w, y - s / 2)], t[0])
		+ poly([(x - w, y - s / 2), (x, y), (x, y + s), (x - w, y + s / 2)], t[1])
		+ poly([(x + w, y - s / 2), (x, y), (x, y + s), (x + w, y + s / 2)], t[2])
	)


def gear(x, y, r, t, teeth=8):
	at = []
	for tooth in range(teeth):
		for turned, reach in ((-0.30, 0.74), (-0.20, 1), (0.20, 1), (0.30, 0.74)):
			at.append(at_angle(x, y, r * reach, 360 * (tooth + turned) / teeth - 90))
	return poly(at, t[1]) + disc(x, y, r * 0.32, CRUST, 0)


def drop(x, y, r, t):
	# Its round part's centre and radius.
	d = placed('M0,-2C.35,-1.2 1,-.6 1,0C1,.55 .55,1 0,1C-.55,1 -1,.55 -1,0C-1,-.6 -.35,-1.2 0,-2Z', x, y, r)
	return path(d, t[1]) + stroke(arc(x, y, r * 0.58, 110, 190), t[0], max(2, r * 0.2), edge=0)


def bolt(x, y, h, t):
	s = h / 40
	return poly([(x + a * s, y + b * s) for a, b in ((4, -20), (-12, 3), (-2, 3), (-5, 20), (12, -5), (2, -5))], t[1])


def flame(x, y, h, t):
	# Its foot's middle and its height, burning up.
	tongue = 'M0,-1C.11,-.7 .4,-.5 .36,-.25C.32,0 -.32,0 -.36,-.25C-.4,-.55 -.07,-.6 0,-1Z'
	return path(placed(tongue, x, y, h), t[1]) + flat(placed(tongue, x, y, h * 0.55), t[0])


def spark(x, y, r, t, rays=4):
	at = [at_angle(x, y, r * (1 if ray % 2 == 0 else 0.36), 180 * ray / rays - 90) for ray in range(2 * rays)]
	return poly(at, t[1])


def dart(x, y, t, s=1.0):
	# A ship from above, its nose up.
	left = ((0, -24), (-7, -8), (-8, 4), (-19, 15), (-19, 22), (-7, 19), (-5, 24), (0, 24))
	return halves([(x + a * s, y + b * s) for a, b in left], x, STEEL[0], STEEL[1]) + flat(
		round_(x, y - 6 * s, 3 * s, 6 * s), t[2]
	)


def snowflake(x, y, r, colour):
	d = ''
	for arm in range(6):
		angle = 60 * arm - 90
		tip, fork = at_angle(x, y, r, angle), at_angle(x, y, r * 0.55, angle)
		d += f'M{n(x)},{n(y)}L{n(tip[0])},{n(tip[1])}'
		for side in (-45, 45):
			end = at_angle(*fork, r * 0.36, angle + side)
			d += f'M{n(fork[0])},{n(fork[1])}L{n(end[0])},{n(end[1])}'
	return stroke(d, colour, 3.5)


def tank(x, y, w, h, t, cap=None):
	# A standing cylinder from its top left corner.
	e = w * 0.2
	side = f'M{n(x)},{n(y)}v{n(h)}a{n(w / 2)},{n(e)} 0 0 0 {n(w)},0v-{n(h)}Z'
	light = f'M{n(x + w * 0.12)},{n(y)}v{n(h + e * 0.5)}h{n(w * 0.18)}v-{n(h)}Z'
	return path(side, t[1]) + flat(light, t[0]) + path(round_(x + w / 2, y, w / 2, e), (cap or t)[0])


def wrench(x, y, length, degrees, t):
	d = 'M-.45,-2.5L-.45,-1.5L.45,-1.5L.45,-2.5C1.2,-2.2 1.2,-.9 .55,-.6L.55,2.5C.55,3.2 -.55,3.2 -.55,2.5L-.55,-.6'
	d += 'C-1.2,-.9 -1.2,-2.2 -.45,-2.5Z'
	return turn(degrees, x, y, path(placed(d, x, y, length / 5), t[1]))


def coin(x, y, r, t):
	return disc(x, y, r, t[1]) + stroke(round_(x, y, r * 0.55), t[2], 2, edge=0)


def cycle(x, y, r, colour, width=6, arrows=2):
	parts = ''
	span = 360 / arrows
	for arrow in range(arrows):
		start = arrow * span - 70
		end = start + span - 48
		parts += stroke(arc(x, y, r, start, end), colour, width)
		tip = at_angle(x, y, r, end + 26)
		parts += poly([at_angle(x, y, r + width * 1.5, end), tip, at_angle(x, y, r - width * 1.5, end)], colour)
	return parts


def ground():
	return rect(5, 83, 86, 7, STEEL[2], 2)


def hall(x, top, w, teeth, glass, wall=STEEL[1]):
	# A factory with a saw-toothed roof, standing on the ground, its roof lights to the left.
	each, rise = w / teeth, 12
	at = [(x, 84)]
	for tooth in range(teeth):
		at += [(x + tooth * each, top), (x + tooth * each + each * 0.35, top - rise), (x + (tooth + 1) * each, top)]
	parts = poly(at + [(x + w, 84)], wall)
	for tooth in range(teeth):
		left = x + tooth * each
		parts += flat(
			points([(left + 2, top), (left + each * 0.35, top - rise + 3), (left + each * 0.35, top)]), glass
		)
	return parts


def chimney(x, top, w, t, foot=84):
	return (
		poly([(x + w * 0.12, top), (x + w * 0.88, top), (x + w, foot), (x, foot)], STEEL[1])
		+ flat(
			points(
				[(x + w * 0.22, top + 2), (x + w * 0.42, top + 2), (x + w * 0.35, foot - 2), (x + w * 0.15, foot - 2)]
			),
			STEEL[0],
		)
		+ rect(x, top, w, 6, t[1])
	)


def smoke(x, y, r):
	return disc(x + r * 1.5, y - r * 1.1, r * 1.25, STEEL[1]) + disc(x, y, r, STEEL[0])


def windows(x, y, columns, rows, colour, step=9, w=5, h=5):
	return ''.join(flat(box(x + step * c, y + step * r, w, h), colour) for c in range(columns) for r in range(rows))


# --- The ship's defence.


def shielded(x, y, t, full, spans):
	parts = ''
	for start, end in spans:
		if full:
			parts += stroke(arc(x, y, 42, start - 8, end + 8), GOLD[1], 5)
		parts += stroke(arc(x, y, 32, start, end), t[1], 8) + stroke(arc(x, y, 33.5, start, end), t[0], 2.5, edge=0)
	return parts


@icon('SkillShipShieldsFront', 'defence')
def shields_front(t, full):
	return dart(48, 64, t) + shielded(48, 58, t, full, [(-145, -35)])


@icon('SkillShipShieldsSide', 'defence')
def shields_side(t, full):
	return dart(48, 48, t, 0.95) + shielded(48, 48, t, full, [(145, 215), (-35, 35)])


@icon('SkillShipShieldsRear', 'defence')
def shields_rear(t, full):
	return dart(48, 31, t) + shielded(48, 38, t, full, [(35, 145)])


def bow():
	return halves([(48, 30), (28, 54), (12, 74), (12, 90), (48, 90)], 48, STEEL[1], STEEL[2])


def stern(t):
	nozzles = ''.join(
		poly([(x + 3, 44), (x + 13, 44), (x + 17, 58), (x - 1, 58)], STEEL[0])
		+ flat(points([(x + 1, 60), (x + 15, 60), (x + 8, 74)]), t[2])
		for x in (13, 67)
	)
	return nozzles + halves([(48, 5), (26, 5), (12, 24), (12, 46), (48, 46)], 48, STEEL[1], STEEL[2])


def guns(t, full):
	# A turret at 48, 62 that fires up.
	parts = ''
	for x in (34, 48, 62) if full else (40, 56):
		parts += rect(x - 3.5, 18, 7, 40, STEEL[0]) + rect(x - 5.5, 12, 11, 9, (GOLD if full else t)[1], 1)
	return parts + path(box(26, 50, 44, 28, 9), t[1]) + flat(box(31, 54, 34, 5, 2), t[0]) + disc(48, 68, 5, t[2])


@icon('SkillShipGunsFront', 'defence')
def guns_front(t, full):
	return bow() + guns(t, full)


@icon('SkillShipGunsRear', 'defence')
def guns_rear(t, full):
	return stern(t) + turn(180, 48, 48, guns(t, full))


def laser(t, full):
	# A lens at 48, 66 that burns what is above.
	parts = ''
	for x in (32, 64) if full else (48,):
		beam = f'M{x},58L48,21'
		parts += stroke(beam, t[1], 8) + stroke(beam, t[0], 3, edge=0)
		parts += (
			path(box(x - 12, 54, 24, 26, 5), STEEL[1]) + disc(x, 62, 7.5, t[1]) + flat(round_(x - 2, 60, 2.5), t[0])
		)
	return parts + spark(48, 21, 17 if full else 15, GOLD if full else (t[0], t[0], t[1]), 6)


@icon('SkillShipLasersFront', 'defence')
def lasers_front(t, full):
	return bow() + laser(t, full)


@icon('SkillShipLasersRear', 'defence')
def lasers_rear(t, full):
	return stern(t) + turn(180, 48, 48, laser(t, full))


@icon('SkillShipCountermeasures', 'defence')
def countermeasures(t, full):
	ends = [(16, 42), (28, 20), (48, 17), (68, 20), (80, 42)] if full else [(20, 32), (48, 16), (76, 32)]
	parts = ''
	for index, (x, y) in enumerate(ends):
		parts += stroke(f'M48,74Q{n(48 + (x - 48) * 0.35)},{n(y + 8)} {x},{y}', STEEL[1], 3)
		parts += spark(x, y, 11, GOLD if full and index % 2 == 0 else t)
	return parts + poly([(28, 66), (68, 66), (76, 90), (20, 90)], STEEL[1]) + rect(32, 60, 32, 10, t[1], 2)


# --- Its drive.


def bell(x, top, w, h, t):
	block = rect(x - w * 0.28, top, w * 0.56, h * 0.4, t[1], 2)
	left = [
		(x, top + h * 0.4),
		(x - w * 0.2, top + h * 0.4),
		(x - w * 0.42, top + h * 0.7),
		(x - w * 0.5, top + h),
		(x, top + h),
	]
	return block + halves(left, x, STEEL[0], STEEL[1])


@icon('SkillShipEngineThrust', 'drive')
def thrust(t, full):
	def burn(x, y, h, tint):
		return turn(180, x, y, flame(x, y, h, tint))

	parts = ''
	if full:
		for x in (20, 76):
			parts += burn(x, 46, 32, t) + bell(x, 12, 26, 36, t)
	return parts + burn(48, 52, 40 if full else 32, GOLD if full else t) + bell(48, 6, 40, 50, t)


@icon('SkillShipManoeuvringJets', 'drive')
def jets(t, full):
	parts = ''
	for side in range(0, 360, 90) if full else (90, 270):
		puff = flame(48, 28, 23, GOLD if full else t) + poly([(41, 34), (55, 34), (59, 25), (37, 25)], STEEL[1])
		parts += turn(side, 48, 48, puff)
	return parts + rect(31, 31, 34, 34, STEEL[1], 6) + flat(box(36, 35, 24, 5, 2), STEEL[0]) + disc(48, 51, 8, t[1])


@icon('SkillShipAttitudeControl', 'drive')
def attitude(t, full):
	def ring(degrees, colour, front):
		half = f'M9,48A39,16 0 0 {0 if front else 1} 87,48'
		return turn(degrees, 48, 48, stroke(half, colour, 5))

	rings = [(-25, GOLD[1]), (65, t[1])] if full else [(-25, t[1])]
	return ''.join(ring(*r, False) for r in rings) + dart(48, 48, t, 0.95) + ''.join(ring(*r, True) for r in rings)


# --- Its sensors, and running quiet.


@icon('SkillShipSensorLongRange', 'sensors')
def long_range(t, full):
	parts = ''.join(
		stroke(arc(58, 38, r, -85, -5), GOLD[1] if full else t[0], 4) for r in ((13, 21, 29) if full else (13,))
	)
	parts += poly([(34, 62), (42, 62), (52, 90), (20, 90)], STEEL[1])
	parts += stroke('M38,58L58,38', STEEL[0], 4) + path('M14,30A36,36 0 0 0 66,82Z', t[1])
	return move(2, -2, parts, stroke('M17,40A31,31 0 0 0 40,72', t[0], 3, edge=0), disc(58, 38, 5.5, STEEL[0]))


@icon('SkillShipSensorFireControl', 'sensors')
def fire_control(t, full):
	parts = stroke(round_(48, 48, 27), t[1], 5)
	for side in range(0, 360, 90):
		parts += turn(side, 48, 48, stroke('M48,8V26', t[0], 5))
	if not full:
		return parts + disc(48, 48, 6, t[1])
	for side in range(0, 360, 90):
		parts += turn(side, 48, 48, stroke('M10,24V10H24', GOLD[1], 5))
	return parts + turn(45, 48, 48, dart(48, 48, t, 0.72))


@icon('SkillShipSensorCommercial', 'sensors')
def commercial(t, full):
	parts = stroke('M64,64L83,83', t[2], 11) + disc(42, 42, 33, (GOLD if full else t)[1])
	parts += disc(42, 42, 26, DARK)
	if full:
		return parts + cube(31, 40, 11, t) + cube(53, 40, 11, t) + cube(42, 47, 11, GOLD)
	return parts + cube(42, 42, 14, STEEL)


@icon('SkillShipStealthCoating', 'sensors')
def stealth(t, full):
	left = [(48, 18), (8, 56), (20, 66), (34, 56), (48, 74)]
	right = [(96 - x, y) for x, y in left]
	if not full:
		return (
			poly(left, t[2])
			+ flat(points([(48, 24), (16, 55), (48, 44)]), t[1])
			+ stroke('M48,18L88,56L76,66L62,56L48,74', t[0], 3.5, '5 7')
		)
	halo = [(48, 8), (6, 52), (20, 77), (35, 67), (48, 87), (61, 67), (76, 77), (90, 52)]
	return (
		stroke(points(halo), GOLD[1], 3, '5 7')
		+ poly(left, t[2])
		+ poly(right, DARK)
		+ flat(points([(48, 24), (16, 55), (48, 44)]), t[1])
		+ flat(points([(48, 24), (80, 55), (48, 44)]), t[2])
	)


@icon('SkillShipEmissionsControl', 'sensors')
def emissions(t, full):
	parts = ''
	if full:
		for x in (6, 72):
			parts += ''.join(rect(x, y, 18, 7, t[1], 2) for y in (12, 22, 32, 42))
	return parts + bell(48, 6, 40, 42, t) + snowflake(48, 70, 20 if full else 16, GOLD[1] if full else t[0])


# --- Its computers.


@icon('SkillShipNavigationComputer', 'compute')
def navigation(t, full):
	parts = disc(48, 48, 41 if full else 36, (GOLD if full else STEEL)[1]) + disc(48, 48, 32 if full else 29, DARK)
	for tick in range(0, 360, 30 if full else 90):
		parts += turn(tick, 48, 48, stroke('M48,20.5V25', t[0], 3, edge=0))
	if full:
		parts += spark(48, 48, 29, GOLD)
	needle = poly([(48, 22), (57, 48), (39, 48)], t[1]) + poly([(48, 74), (57, 48), (39, 48)], STEEL[0])
	return parts + turn(35, 48, 48, needle) + disc(48, 48, 4, CRUST, 0)


@icon('SkillShipTraderAI', 'compute')
def trader(t, full):
	heights = (16, 24, 34, 44) if full else (12, 18, 26)
	parts = rect(6, 10, 84, 62, STEEL[1], 5) + rect(12, 16, 72, 50, DARK, 2, 0) + rect(34, 74, 28, 10, STEEL[2])
	step = 60 / len(heights)
	for index, h in enumerate(heights):
		parts += flat(box(18 + index * step, 62 - h, step - 5, h), t[1])
	return parts + coin(72, 72, 17, GOLD if full else t)


# --- Its hold, stores and crew.


@icon('SkillShipCargoHolds', 'stores')
def cargo(t, full):
	if not full:
		return cube(48, 34, 19, t) + cube(31, 56, 19, t) + cube(65, 56, 19, t)
	s = 18
	w = s * 0.87
	layers = ''
	for y in (62, 62 - s):
		layers += (
			cube(48, y - s / 2, s, t) + cube(48 - w, y, s, t) + cube(48 + w, y, s, t) + cube(48, y + s / 2, s, t)
		)
	return layers + cube(48, 62 - 2 * s, s, GOLD)


@icon('SkillShipFuelBunkers', 'stores')
def fuel(t, full):
	if full:
		return (
			tank(7, 32, 30, 48, t, GOLD)
			+ tank(59, 32, 30, 48, t, GOLD)
			+ tank(29, 18, 38, 64, t, GOLD)
			+ drop(48, 60, 10, GOLD)
		)
	return tank(26, 22, 44, 58, t) + drop(48, 58, 11, STEEL)


@icon('SkillShipSalvageRig', 'stores')
def salvage(t, full):
	claw = path('M44,30C20,34 12,54 24,78L36,70C30,58 32,48 46,44Z', t[1])
	scrap = (
		cube(48, 64, 18, GOLD)
		if full
		else poly([(36, 64), (46, 58), (50, 65), (61, 60), (58, 76), (66, 84), (34, 86)], STEEL[1])
	)
	return (
		stroke('M48,8V24', STEEL[0], 5)
		+ scrap
		+ claw
		+ flip(path('M44,30C20,34 12,54 24,78L36,70C30,58 32,48 46,44Z', t[2]))
		+ rect(34, 22, 28, 16, STEEL[1], 4)
	)


@icon('SkillShipLifeSupport', 'stores')
def life_support(t, full):
	heart = path('M48,82C20,60 12,46 12,32C12,12 38,6 48,26C58,6 84,12 84,32C84,46 76,60 48,82Z', t[1])
	heart += stroke('M20,44H36L42,30L52,60L58,44H76', GOLD[1] if full else '#ffffff', 5)
	if not full:
		return heart
	return (
		tank(6, 38, 22, 44, STEEL, GOLD)
		+ tank(68, 38, 22, 44, STEEL, GOLD)
		+ stroke('M17,36V14H32M79,36V14H64', STEEL[0], 4)
		+ '<g transform="translate(7.2 6) scale(.85)">'
		+ heart
		+ '</g>'
	)


@icon('SkillShipAlgaeRecycler', 'stores')
def algae(t, full):
	level = 40 if full else 58
	wide = 32 * (level - 30) / 50 + 9
	parts = path('M39,12V32L13,80Q11,88 20,88H76Q85,88 83,80L57,32V12Z', DARK)
	parts += flat(
		points([(48 - wide + 3, level), (48 + wide - 3, level), (79, 81), (76, 85), (20, 85), (17, 81)]), t[1]
	)
	for x, y in ((38, 80), (56, 82)) if not full else ((30, 80), (46, 82), (64, 80)):
		parts += stroke(f'M{x},{y}q-7,-8 0,-15t0,-13', t[2], 5, edge=0)
	for x, y, r in ((50, 70, 4), (62, 74, 3)) if not full else ((38, 60, 4), (55, 66, 5), (52, 48, 4), (70, 72, 3)):
		parts += flat(round_(x, y, r), t[0])
	parts += stroke('M39,12V32L13,80Q11,88 20,88H76Q85,88 83,80L57,32V12', STEEL[0], 3, edge=0)
	return parts + rect(34, 7, 28, 9, GOLD[1] if full else STEEL[1], 3)


def crewman(x, y, s, t):
	body = placed('M-22,46C-22,18 22,18 22,46Z', x, y, s)
	return (
		path(body, t[1]) + disc(x, y, 15 * s, STEEL[0]) + path(box(x - 10 * s, y - 6 * s, 20 * s, 11 * s, 4), t[2], 0)
	)


@icon('SkillShipCrewTraining', 'stores')
def crew(t, full):
	if not full:
		return crewman(48, 34, 1.15, t)
	mate = (t[1], t[2], t[2])
	return (
		crewman(21, 28, 0.75, mate)
		+ crewman(75, 28, 0.75, mate)
		+ crewman(48, 41, 1.0, t)
		+ spark(48, 77, 10, GOLD, 5)
	)


@icon('SkillShipDamageControl', 'stores')
def damage(t, full):
	parts = rect(8, 8, 62, 62, STEEL[1], 5) + flat(box(12, 12, 54, 5, 2), STEEL[0])
	parts += ''.join(flat(round_(x, y, 2.5), CRUST) for x in (16, 62) for y in (23, 62))
	if full:
		parts += rect(20, 26, 36, 32, t[1], 2) + ''.join(
			disc(x, y, 2.5, GOLD[1], 0) for x in (26, 50) for y in (32, 52)
		)
	else:
		parts += flat('M36,8L30,26L40,34L28,52L46,36L38,26L46,8Z', CRUST)
	return parts + wrench(60, 60, 66, -45, t) + (spark(30, 72, 15, GOLD, 4) if full else '')


@icon('SkillShipSparesLockers', 'stores')
def spares(t, full):
	def locker(x, w):
		return (
			rect(x, 8, w, 80, t[1], 3)
			+ rect(x + 6, 14, w - 12, 68, DARK, 1, 0)
			+ ''.join(flat(box(x + 6, y, w - 12, 4), t[0]) for y in (35, 58))
		)

	if not full:
		return (
			locker(26, 44)
			+ gear(48, 25, 9, STEEL)
			+ rect(37, 48, 12, 10, STEEL[1], 0, 0)
			+ rect(38, 70, 20, 12, STEEL[2], 0, 0)
		)
	return (
		locker(6, 44)
		+ locker(48, 42)
		+ gear(28, 25, 10, GOLD)
		+ gear(69, 48, 9, STEEL)
		+ rect(17, 46, 10, 12, STEEL[1], 0, 0)
		+ rect(30, 50, 10, 8, STEEL[0], 0, 0)
		+ rect(16, 68, 22, 14, STEEL[1], 0, 0)
		+ rect(60, 23, 18, 12, STEEL[1], 0, 0)
		+ rect(59, 70, 9, 12, STEEL[0], 0, 0)
		+ rect(71, 66, 9, 16, GOLD[1], 0, 0)
	)


# --- The yards and the ports.


def hull(x, y, length, h, t):
	# A ship from its side, its nose to the right.
	at = [(x, y), (x + length * 0.72, y), (x + length, y + h * 0.6), (x + length * 0.8, y + h), (x, y + h)]
	return (
		rect(x - 6, y + h * 0.2, 7, h * 0.6, STEEL[2])
		+ poly(at, STEEL[1])
		+ flat(
			points(
				[(x + 3, y + 3), (x + length * 0.71, y + 3), (x + length * 0.82, y + h * 0.35), (x + 3, y + h * 0.35)]
			),
			STEEL[0],
		)
		+ flat(
			points(
				[
					(x + length * 0.66, y + 4),
					(x + length * 0.74, y + 4),
					(x + length * 0.84, y + h * 0.35),
					(x + length * 0.66, y + h * 0.35),
				]
			),
			t[2],
		)
	)


@icon('SkillYardDrydock', 'yards')
def drydock(t, full):
	top = 10 if full else 44
	at = [(6, top), (20, top), (20, 76), (76, 76), (76, top), (90, top), (90, 90), (6, 90)]
	parts = poly(at, t[1]) + flat(box(9, top + 3, 4, 84 - top), t[0]) + dart(48, 46, t, 1.15)
	for y in (32, 46, 60) if full else (60,):
		parts += stroke(f'M20,{y}H{30 if y > 50 else 34}M76,{y}H{66 if y > 50 else 62}', STEEL[0], 4)
	if full:
		parts += rect(4, 38, 88, 10, GOLD[1], 2) + rect(38, 34, 20, 18, STEEL[1], 3)
	return parts


@icon('SkillYardOutfitting', 'yards')
def outfitting(t, full):
	def hook(x, module):
		return stroke(f'M{x},14V30', STEEL[0], 3) + module

	turret = rect(28, 30, 24, 14, (GOLD if full else t)[1], 3) + rect(50, 33, 16, 6, STEEL[0])
	parts = rect(5, 7, 86, 9, t[1], 2) + hook(40, turret) + hull(13, 58, 74, 26, t)
	if full:
		parts += (
			rect(16, 48, 9, 11, t[1], 1)
			+ rect(34, 52, 24, 7, t[1], 1)
			+ stroke('M72,60V38', STEEL[0], 4)
			+ disc(72, 36, 6, t[1])
		)
	return parts


@icon('SkillYardModularHulls', 'yards')
def modular(t, full):
	def segment(x, w, tone):
		return rect(x, 34, w, 40, tone) + flat(box(x + 3, 37, w - 6, 10), t[0])

	nose = poly([(69, 34), (77, 34), (90, 56), (80, 74), (69, 74)], t[1])
	tail = rect(5, 44, 9, 20, STEEL[2])
	if not full:
		return tail + segment(13, 20, t[1]) + segment(41, 20, t[1]) + nose
	parts = (
		poly([(12, 36), (18, 12), (30, 12), (38, 36)], t[2])
		+ tail
		+ ''.join(segment(12 + 19 * i, 19, t[1]) for i in range(3))
	)
	return parts + nose + ''.join(rect(x - 3, 29, 6, 50, GOLD[1], 2) for x in (31, 50, 69))


@icon('SkillYardRefitDocks', 'yards')
def refit(t, full):
	parts = cycle(48, 48, 37, (GOLD if full else t)[1], 6, 2)
	return parts + dart(48, 48, t, 1.0 if full else 0.85) + (wrench(48, 52, 40, 45, t) if full else '')


def tower(x, top, t, glass):
	# A port's control tower, its glass flaring under a flat roof.
	parts = poly([(x - 5, top + 20), (x + 5, top + 20), (x + 8, 84), (x - 8, 84)], STEEL[1])
	parts += stroke(f'M{x},{top}V{top - 9}', STEEL[0], 3)
	parts += poly([(x - 15, top + 4), (x + 15, top + 4), (x + 10, top + 21), (x - 10, top + 21)], glass)
	return parts + rect(x - 17, top, 34, 6, t[1], 2)


@icon('ProjectPublicPort', 'yards')
def public_port(t, full):
	if not full:
		return tower(28, 28, t, t[0]) + dart(66, 60, t, 0.8) + ground()
	return (
		dart(19, 57, t, 0.75)
		+ dart(77, 57, t, 0.75)
		+ tower(48, 14, t, GOLD[1])
		+ rect(5, 78, 28, 7, t[1], 1)
		+ rect(63, 78, 28, 7, t[1], 1)
		+ ground()
	)


@icon('SkillYardWarehousing', 'yards')
def warehousing(t, full):
	def bay(x, top, w, slats):
		parts = rect(x, top, w, 88 - top, STEEL[1], 3) + flat(box(x + 3, top + 3, w - 6, 3), STEEL[0])
		parts += rect(x + 8, top + 9, w - 16, 79 - top, DARK)
		return parts + ''.join(rect(x + 8, top + 9 + 7 * slat, w - 16, 7, t[1]) for slat in range(slats))

	if not full:
		return bay(16, 20, 64, 3) + cube(48, 72, 14, t)
	parts = bay(5, 6, 86, 1) + cube(37, 54, 12.5, t) + cube(59, 54, 12.5, t)
	return parts + cube(48, 35, 12.5, GOLD) + ''.join(cube(x, 73, 12.5, t) for x in (26, 48, 70))


# --- Farming and water.


def leaf(x, y, length, degrees, t):
	d = placed('M0,0C.2,-.45 .7,-.39 1,0C.7,.21 .3,.21 0,0Z', x, y, length)
	return turn(degrees, x, y, path(d, t[1]))


def wheat(x, top, foot, t):
	parts = stroke(f'M{x},{top + 8}V{foot}', t[1], 3.5)
	for row in range(4):
		y = top + 12 + row * 8
		parts += leaf(x, y, 12, -50, GOLD) + leaf(x, y, 12, -130, (GOLD[0], GOLD[0], GOLD[1]))
	return parts + leaf(x, top + 8, 12, -90, GOLD)


def soil():
	return path('M6,90C10,72 30,72 48,72S86,72 90,90Z', STEEL[2])


@icon('SkillAgriculture', 'farming')
def agriculture(t, full):
	if not full:
		return (
			stroke('M48,76V44', t[1], 5)
			+ leaf(48, 50, 32, -35, t)
			+ leaf(48, 50, 32, -145, (t[0], t[0], t[1]))
			+ soil()
		)
	return (
		wheat(22, 20, 78, t)
		+ wheat(74, 20, 78, t)
		+ wheat(48, 10, 78, t)
		+ leaf(48, 74, 26, -30, t)
		+ leaf(48, 74, 26, -150, t)
		+ soil()
	)


@icon('SkillIrrigation', 'farming')
def irrigation(t, full):
	parts = path('M6,90L18,54H78L90,90Z', STEEL[2])
	parts += path('M40,54H56C54,64 66,74 68,90H30C32,74 42,66 40,54Z', t[1])
	parts += stroke('M41,82q5,-5 9,0t9,0', t[0], 3, edge=0) + stroke('M43,68q4,-4 7,0t6,0', t[0], 2.5, edge=0)
	if full:
		for x, y in ((24, 66), (16, 84), (72, 66), (80, 84)):
			parts += leaf(x, y, 13, -45, GOLD) + leaf(x, y, 13, -135, GOLD)
	return (
		parts
		+ drop(48, 34 if full else 32, 15 if full else 11, t)
		+ (drop(24, 36, 8, t) + drop(72, 36, 8, t) if full else '')
	)


@icon('SkillWaterTreatment', 'farming')
def water(t, full):
	parts = cycle(48, 48, 35, (GOLD if full else STEEL)[1], 6, 3 if full else 2)
	return parts + drop(48, 56, 17 if full else 13, t) + (flat(round_(42, 48, 3.5), '#ffffff') if full else '')


@icon('FacilityRemediation', 'farming')
def remediation(t, full):
	# Fouled ground, cracked and bare, washed by a treatment tank until it grows again.
	bed = path('M38,84C44,66 82,66 90,84Z', t[2] if full else STEEL[2])
	if full:
		bed = stroke('M65,72V50', t[1], 5) + leaf(65, 56, 24, -35, GOLD) + leaf(65, 56, 24, -145, t) + bed
	else:
		bed += stroke('M62,72L57,77L63,83M74,74L78,82', CRUST, 2.5, edge=0)
	pipe = stroke('M22,24V14H65V24', STEEL[0], 5)
	return pipe + tank(8, 26, 28, 56, t if full else STEEL) + drop(65, 38 if full else 46, 7 if full else 10, t) + bed + ground()


# --- Industry.


def pickaxe(degrees, t):
	head = path('M16,30C30,12 66,12 80,30C64,24 32,24 16,30Z', t[1])
	return turn(degrees, 48, 48, stroke('M48,20V84', STEEL[2], 6) + head + rect(42, 15, 12, 14, STEEL[0], 2))


@icon('SkillMining', 'industry')
def mining(t, full):
	rock = poly([(8, 90), (14, 68), (32, 58), (52, 64), (64, 58), (82, 70), (90, 90)], STEEL[1])
	rock += flat(points([(16, 69), (32, 61), (44, 65), (30, 76)]), STEEL[0])
	if not full:
		return pickaxe(35, t) + rock
	ore = ''.join(
		poly([(x, y - 9), (x + 9, y - 2), (x + 5, y + 8), (x - 6, y + 7), (x - 9, y - 2)], GOLD[1])
		for x, y in ((30, 80), (52, 72), (70, 81))
	)
	return pickaxe(40, t) + pickaxe(-40, t) + rock + ore


@icon('SkillSmelting', 'industry')
def smelting(t, full):
	hot = GOLD if full else t
	pot = path('M22,14H70L64,50Q46,60 28,50Z', STEEL[1]) + flat('M26,20H34L37,50L31,48Z', STEEL[0])
	pot += path(round_(46, 14, 25, 7), hot[1]) + rect(20, 30, 52, 7, t[1], 2)
	parts = stroke('M72,40C76,46 76,56 76,74', hot[1], 7) + turn(24, 46, 34, pot)
	parts += poly([(58, 72), (92, 72), (86, 90), (64, 90)], STEEL[2])
	if full:
		for x, y in ((8, 78), (32, 78), (20, 65)):
			parts += poly([(x + 4, y), (x + 20, y), (x + 24, y + 12), (x, y + 12)], GOLD[1])
	return parts


def crane(x, top, reach, t):
	parts = stroke(f'M{x},{top + 2}L{x + reach * 0.75},{top + 14}M{x},{top + 2}L{x - 14},{top + 14}', STEEL[1], 2)
	parts += rect(x - 5, top, 10, 88 - top, t[1])
	parts += ''.join(stroke(f'M{x - 3},{y}l6,8', t[2], 2.5, edge=0) for y in range(top + 24, 80, 12))
	return parts + rect(x - 20, top + 13, reach + 20, 8, t[1], 1) + rect(x - 22, top + 13, 12, 14, STEEL[2], 1)


@icon('SkillConstruction', 'industry')
def construction(t, full):
	parts = crane(26, 8, 62, t)
	if not full:
		parts += stroke('M72,30V44', STEEL[0], 3) + rect(62, 44, 20, 9, STEEL[1], 1)
		return parts + stroke('M46,86V66M64,86V66M82,86V66M46,66H82', STEEL[0], 5) + ground()
	parts += stroke('M80,30V36', STEEL[0], 3) + rect(42, 38, 30, 48, STEEL[1]) + rect(66, 54, 24, 32, STEEL[2])
	parts += windows(47, 44, 3, 4, GOLD[1], 8, 5, 6) + windows(76, 60, 1, 2, GOLD[1], 8, 7, 6)
	return parts + ground()


def limb(x0, y0, x1, y1, w, colour):
	return stroke(f'M{x0},{y0}L{x1},{y1}', colour, w)


@icon('SkillRobotics', 'industry')
def robotics(t, full):
	parts = path('M12,90V82Q12,72 24,72H40Q52,72 52,82V90Z', STEEL[2])
	parts += limb(32, 70, 24, 38, 13, t[1]) + limb(24, 38, 58, 20, 11, t[1])
	parts += (
		disc(32, 70, 9, STEEL[1])
		+ disc(24, 38, 8.5, STEEL[0])
		+ limb(58, 20, 70, 38, 8, STEEL[1])
		+ disc(58, 20, 7, STEEL[0])
	)
	parts += stroke('M60,54V46L70,40L80,46V54', STEEL[0], 5)
	if full:
		return parts + gear(70, 66, 19, GOLD)
	return parts


def axe_head(x, y, s, fill, edge=LINE):
	# Its blade down, the butt it is cast from up.
	return path(placed('M-6,-22L6,-22L8,2Q12,12 22,18Q0,30 -22,18Q-12,12 -8,2Z', x, y, s), fill, edge)


@icon('ProjectBronzeMetallurgy', 'industry')
def bronze(t, full):
	# An axe cast in its stone mould, then broken out of it and hafted.
	if not full:
		mould = rect(12, 8, 72, 80, STEEL[2], 7) + flat(box(17, 13, 62, 5, 2), STEEL[1])
		return (
			mould
			+ rect(42, 8, 12, 20, t[1], 0, 0)
			+ axe_head(48, 50, 1.25, t[1])
			+ stroke('M44,32L42,52', t[0], 3, edge=0)
		)
	mould = rect(6, 40, 50, 50, STEEL[1], 5) + axe_head(31, 65, 0.85, DARK)
	haft = stroke('M48,12V86', STEEL[2], 7)
	head = turn(-90, 48, 30, axe_head(50, 32, 1.1, GOLD[1]) + stroke('M46,14L44,30', GOLD[0], 3, edge=0))
	return mould + turn(22, 48, 48, haft + head)


@icon('FacilityWorkshop', 'industry')
def workshop(t, full):
	parts = chimney(66, 22, 12, t) + smoke(73, 17, 4.5) if full else ''
	parts += (
		rect(16, 44, 64, 41, STEEL[1])
		+ poly([(6, 46), (48, 14), (90, 46)], t[1])
		+ flat(points([(14, 43), (48, 17), (52, 20), (24, 43)]), t[0])
	)
	parts += rect(26, 54, 44, 30, DARK, 1, 0)
	metal = GOLD if full else STEEL
	anvil = path('M28,60H68V66Q58,68 56,74H62V82H36V74H42Q40,66 28,64Z', metal[1])
	return parts + anvil + ground()


@icon('FacilitySmelter', 'industry')
def smelter(t, full):
	hot = GOLD if full else t
	parts = ''
	if full:
		for x in (62, 76):
			parts += path(f'M{x},84V40Q{x},30 {x + 7},30Q{x + 14},30 {x + 14},40V84Z', STEEL[1]) + rect(
				x, 48, 14, 6, t[1]
			)
		parts += smoke(44, 14, 4)
	parts += halves([(38, 16), (30, 16), (26, 40), (14, 60), (18, 84), (38, 84)], 38, STEEL[0], STEEL[1])
	parts += rect(27, 14, 22, 7, t[1]) + rect(16, 48, 44, 6, t[1])
	parts += path('M28,84V74Q28,64 38,64Q48,64 48,74V84Z', hot[1]) + flat(
		'M33,84V77Q33,71 38,71Q43,71 43,77V84Z', hot[0]
	)
	return (
		parts + ground() + stroke('M44,82H70', hot[1], 6) + poly([(64, 74), (90, 74), (86, 90), (68, 90)], STEEL[2])
	)


def beam(x, y, w, t):
	# An I-beam end on, running back to the right.
	k, d = w / 6, w * 0.55
	at = [
		(0, 0),
		(6, 0),
		(6, 1.4),
		(3.8, 1.4),
		(3.8, 4.6),
		(6, 4.6),
		(6, 6),
		(0, 6),
		(0, 4.6),
		(2.2, 4.6),
		(2.2, 1.4),
		(0, 1.4),
	]
	back = poly([(x, y), (x + d, y - d * 0.5), (x + w + d, y - d * 0.5), (x + w, y)], t[0])
	back += poly([(x + w, y), (x + w + d, y - d * 0.5), (x + w + d, y + w - d * 0.5), (x + w, y + w)], t[2])
	return back + poly([(x + a * k, y + b * k) for a, b in at], t[1])


@icon('FacilitySteelMill', 'industry')
def steel_mill(t, full):
	parts = hall(6, 32, 84 if full else 64, 3 if full else 2, t[1]) + ground()
	if full:
		return parts + beam(12, 66, 22, t) + beam(47, 66, 22, t) + beam(29, 42, 22, GOLD)
	return parts + beam(40, 57, 30, t)


def flask(x, y, h, t, fill):
	# A conical flask, its foot's middle and its height.
	w = h * 0.42
	d = placed('M-.13,-1L-.13,-.6L-.42,-.06Q-.42,0 -.34,0L.34,0Q.42,0 .42,-.06L.13,-.6L.13,-1Z', x, y, h)
	liquid = points(
		[(x - w * 0.62, y - h * 0.32), (x + w * 0.62, y - h * 0.32), (x + w - 2, y - 3), (x - w + 2, y - 3)]
	)
	return path(d, STEEL[0]) + flat(liquid, fill[1]) + rect(x - w * 0.42, y - h - 2, w * 0.84, 6, STEEL[1], 1)


@icon('FacilityChemicalPlant', 'industry')
def chemical(t, full):
	parts = stroke('M20,30V18H54V34', STEEL[0], 5) + tank(8, 34, 24, 46, t)
	if full:
		parts += stroke('M54,18H78V34', STEEL[0], 5) + tank(66, 34, 24, 46, t)
	return parts + tank(40, 34, 26, 46, STEEL) + ground() + flask(48 if full else 64, 88, 48, t, GOLD if full else t)


@icon('FacilityRefinery', 'industry')
def refinery(t, full):
	def column(x, top, w):
		parts = path(f'M{x},84V{top + w / 2}A{w / 2},{w / 2} 0 0 1 {x + w},{top + w / 2}V84Z', STEEL[1])
		parts += flat(box(x + 3, top + w / 2, 3.5, 82 - top - w / 2), STEEL[0])
		return parts + ''.join(rect(x - 2, y, w + 4, 5, t[1], 1) for y in range(top + 16, 76, 16))

	parts = stroke('M78,84V34', STEEL[0], 5) + flame(78, 33, 27 if full else 20, GOLD if full else t)
	parts += stroke('M24,58H60', STEEL[0], 5)
	parts += column(10, 34 if full else 28, 18) + column(48, 42, 18)
	if full:
		parts += column(28, 8, 20)
	return parts + ground()


def cell(x, y, w, h, bars, t, charge):
	parts = (
		rect(x + w * 0.3, y - 6, w * 0.4, 8, STEEL[0], 1)
		+ rect(x, y, w, h, t[1], 4)
		+ rect(x + 5, y + 6, w - 10, h - 12, DARK, 1, 0)
	)
	step = (h - 15) / 4
	return parts + ''.join(
		flat(box(x + 7, y + h - 7.5 - step * (bar + 1), w - 14, step - 2.5), charge) for bar in range(bars)
	)


@icon('FacilityBatteryFactory', 'industry')
def battery_factory(t, full):
	parts = hall(6, 32, 84 if full else 64, 3 if full else 2, t[1]) + ground()
	if full:
		return parts + cell(16, 44, 28, 45, 4, t, GOLD[1]) + cell(52, 44, 28, 45, 4, t, GOLD[1])
	return parts + cell(46, 40, 32, 49, 2, t, t[0])


def rotor(x, y, r, t, blades, hub):
	parts = disc(x, y, r, STEEL[2])
	for blade in range(blades):
		vane = placed('M0,0C-.42,-.4 -.3,-.8 .05,-.92C.12,-.5 .1,-.3 0,0Z', x, y, r)
		parts += turn(360 * blade / blades, x, y, path(vane, t[1], 2))
	return parts + disc(x, y, r * 0.27, hub)


@icon('FacilityTurbineWorks', 'industry')
def turbine_works(t, full):
	parts = hall(6, 32, 84 if full else 64, 3 if full else 2, t[1]) + ground()
	return parts + rotor(
		48 if full else 58, 60, 30 if full else 26, t, 10 if full else 6, (GOLD if full else STEEL)[1]
	)


def robot(x, y, s, t, eyes):
	parts = stroke(f'M{x},{n(y - 16 * s)}V{n(y - 24 * s)}', STEEL[0], 3) + disc(x, y - 26 * s, 4 * s, eyes)
	parts += rect(x - 26 * s, y - 6 * s, 8 * s, 14 * s, STEEL[2], 2) + rect(
		x + 18 * s, y - 6 * s, 8 * s, 14 * s, STEEL[2], 2
	)
	parts += rect(x - 21 * s, y - 17 * s, 42 * s, 36 * s, t[1], 6) + rect(
		x - 15 * s, y - 10 * s, 30 * s, 14 * s, DARK, 4, 0
	)
	parts += flat(round_(x - 7 * s, y - 3 * s, 4 * s), eyes) + flat(round_(x + 7 * s, y - 3 * s, 4 * s), eyes)
	return parts + flat(box(x - 9 * s, y + 9 * s, 18 * s, 4 * s), t[2])


@icon('FacilityRobotFactory', 'industry')
def robot_factory(t, full):
	parts = hall(6, 32, 84 if full else 64, 3 if full else 2, t[1]) + ground()
	if full:
		return (
			parts
			+ robot(22, 68, 0.62, t, GOLD[1])
			+ robot(74, 68, 0.62, t, GOLD[1])
			+ robot(48, 64, 1.05, t, GOLD[1])
		)
	return parts + robot(54, 65, 1.0, t, t[0])


# --- Power.


def pylon(x, top, foot, w, colour):
	lean = w * 0.38
	parts = stroke(f'M{n(x - lean)},{foot}L{n(x - 3)},{top}H{n(x + 3)}L{n(x + lean)},{foot}', colour, 4)
	mid = (top + foot) / 2 + 6
	for side in (-1, 1):
		parts += stroke(f'M{n(x + side * lean)},{foot}L{n(x - side * lean * 0.55)},{n(mid)}', colour, 2.5, edge=0)
	arms = f'M{n(x - w * 0.5)},{top + 12}H{n(x + w * 0.5)}M{n(x - w * 0.62)},{top + 26}H{n(x + w * 0.62)}'
	return parts + stroke(arms, colour, 4)


@icon('SkillElectrification', 'power')
def electrification(t, full):
	wires = 'M7,24Q24,34 48,24T89,24M7,42Q22,52 48,40T89,42'
	if not full:
		return stroke(wires, STEEL[1], 2.5) + pylon(48, 10, 88, 44, t[1])
	parts = (
		pylon(20, 28, 82, 22, t[2])
		+ pylon(76, 28, 82, 22, t[2])
		+ stroke(wires, STEEL[0], 2.5)
		+ pylon(48, 8, 88, 46, t[1])
	)
	return parts + bolt(48, 66, 44, GOLD)


@icon('SkillPowerGeneration', 'power')
def generation(t, full):
	parts = stroke(arc(48, 50, 35, 175, 365), STEEL[2], 12)
	parts += stroke(arc(48, 50, 35, 175, 365 if full else 235), t[1], 10, edge=0)
	if full:
		parts += stroke(arc(48, 50, 35, 318, 365), GOLD[1], 10, edge=0)
	tip = at_angle(48, 50, 30, 338 if full else 232)
	parts += bolt(48, 72, 38, GOLD if full else t)
	return parts + stroke(f'M48,50L{n(tip[0])},{n(tip[1])}', '#ffffff', 5) + disc(48, 50, 7, STEEL[0])


@icon('SkillElectricalEngineering', 'power')
def electrical(t, full):
	legs = (22, 48, 74) if full else (29, 67)
	parts = rect(8, 14, 80, 14, STEEL[1], 2) + rect(8, 72, 80, 14, STEEL[2], 2)
	for index, x in enumerate(legs):
		coil = GOLD if full and index == 1 else t
		parts += rect(x - 5, 22, 10, 56, STEEL[1])
		parts += ''.join(
			rect(x - (11 if full else 15), y, 22 if full else 30, 8, coil[1], 4, 2.5) for y in range(29, 70, 8)
		)
	return parts + flat(box(12, 17, 72, 4, 1), STEEL[0])


@icon('SkillNuclearFission', 'power')
def fission(t, full):
	def orbit(degrees):
		return turn(degrees, 48, 48, stroke(round_(48, 48, 39, 14), t[1], 4))

	parts = ''.join(orbit(d) for d in ((90, 30, 150) if full else (45,)))
	nucleus = ((43, 44, 7.5), (54, 45, 7.5), (48, 54, 7.5))
	parts += ''.join(disc(x, y, r, (GOLD if full else (STEEL[0], STEEL[0]))[1]) for x, y, r in nucleus)
	electrons = ((48, 9), (14, 67.5), (82, 67.5)) if full else ((75.5, 75.5),)
	return parts + ''.join(disc(x, y, 5.5, t[0]) for x, y in electrons)


@icon('SkillNuclearEngineering', 'power')
def nuclear_engineering(t, full):
	parts = path('M18,34Q18,15 48,15T78,34V66Q78,90 48,90T18,66Z', STEEL[1]) + path(
		'M26,36H70V64Q70,82 48,82T26,64Z', t[2], 0
	)
	parts += flat(points([(26, 36), (70, 36), (70, 42), (26, 42)]), t[1])
	for index, x in enumerate((32, 40, 48, 56, 64) if full else (38, 48, 58)):
		parts += rect(x - 2.5, 46, 5, 28, (GOLD if full else (0, t[0]))[1], 1, 0)
		if full:
			parts = rect(x - 2.5, 6 + (index % 2) * 4, 5, 20, STEEL[0], 1) + parts
	return parts + rect(12, 26, 72, 9, STEEL[0], 2)


@icon('SkillSuperconductors', 'power')
def superconductors(t, full):
	# A magnet held up over a cold disc.
	parts = path('M8,74V80A40,10 0 0 0 88,80V74Z', STEEL[2]) + path(round_(48, 74, 40, 10), t[1])
	parts += stroke('M22,71Q32,67 46,67', t[0], 3, edge=0)
	top, half = (8, 24) if full else (16, 18)
	field = 'M18,66Q8,44 18,24M78,66Q88,44 78,24' if full else 'M22,62Q17,48 22,34M74,62Q79,48 74,34'
	parts += path(round_(48, 74, half, 5), t[2], 0) + stroke(field, GOLD[1] if full else t[0], 4)
	parts += rect(48 - half, top, 2 * half, 52 - top, STEEL[1], 3) + flat(
		box(51 - half, top + 3, 2 * half - 6, 4, 1), STEEL[0]
	)
	return parts + snowflake(48, (top + 57) / 2, 15 if full else 11, '#ffffff')


@icon('SkillFusionPower', 'power')
def fusion(t, full):
	parts = stroke(round_(48, 48, 33), STEEL[2], 9)
	for side in range(0, 360, 45 if full else 90):
		parts += turn(side, 48, 48, rect(39, 5, 18, 17, t[1], 3))
	return (
		parts
		+ spark(48, 48, 25 if full else 17, GOLD if full else (t[0], t[0]), 8 if full else 4)
		+ disc(48, 48, 8 if full else 5, '#ffffff', 0)
	)


@icon('SkillFusionEngineering', 'power')
def fusion_engineering(t, full):
	# A tokamak cut through: its plasma either side of the central column, within the magnets' D.
	plasma = GOLD if full else t
	side = path('M52,20H62C82,20 90,36 90,48S82,76 62,76H52Z', DARK) + stroke(
		'M52,20H62C82,20 88,36 88,48S82,76 62,76H52', t[1], 7
	)
	side += path(round_(68, 48, *((11, 19) if full else (9, 16))), plasma[1]) + flat(
		round_(67, 47, *((5, 11) if full else (3, 8))), plasma[0]
	)
	parts = side + flip(side)
	for degrees in (-52, 0, 52) if full else (0,):
		block = turn(degrees, 60, 48, rect(76, 42, 14, 12, STEEL[0], 2))
		parts += block + flip(block)
	if full:
		parts += rect(26, 6, 44, 9, STEEL[1], 2) + rect(26, 81, 44, 9, STEEL[2], 2)
	return parts + rect(42, 10, 12, 76, STEEL[1], 2) + flat(box(45, 13, 3, 70), STEEL[0])


@icon('FacilityCoalPlant', 'power')
def coal(t, full):
	parts = chimney(54, 22, 13, t) + smoke(62, 18, 6)
	if full:
		parts += chimney(74, 26, 13, t) + smoke(80, 22, 4.5) + chimney(34, 30, 13, t) + smoke(41, 26, 5)
	parts += rect(44, 54, 46, 30, STEEL[1]) + windows(50, 60, 4, 1, (GOLD if full else t)[1], 10, 6, 7)
	heap = [(5, 84), (14, 68), (24, 58), (34, 64), (44, 72), (52, 84)]
	parts += (
		poly(heap, DARK)
		+ flat(points([(14, 71), (24, 61), (28, 68), (18, 76)]), STEEL[2])
		+ flat(points([(34, 68), (40, 73), (32, 78)]), STEEL[2])
	)
	return parts + ground()


@icon('FacilityGasPlant', 'power')
def gas(t, full):
	def sphere(x, y, r):
		parts = stroke(f'M{x - r * 0.7},{y}V84M{x + r * 0.7},{y}V84', STEEL[1], 4) + disc(x, y, r, STEEL[1])
		return parts + stroke(arc(x, y, r * 0.72, 190, 260), STEEL[0], 4, edge=0)

	if not full:
		return (
			rect(60, 50, 28, 34, t[1])
			+ chimney(70, 24, 9, t, 52)
			+ ground()
			+ sphere(36, 48, 28)
			+ flame(36, 64, 32, t)
		)
	return (
		rect(66, 56, 24, 28, t[1])
		+ chimney(68, 24, 9, t, 58)
		+ chimney(80, 18, 9, t, 58)
		+ sphere(17, 66, 11)
		+ ground()
		+ sphere(43, 38, 28)
		+ flame(43, 55, 36, GOLD)
	)


def panel(x, y, w, t):
	h, skew = w * 0.62, w * 0.24
	at = [(x + skew, y), (x + w + skew, y), (x + w, y + h), (x, y + h)]
	parts = stroke(f'M{n(x + w * 0.6)},{n(y + h)}V84', STEEL[1], 5) + poly(at, t[1])
	parts += flat(
		points([(x + skew + 2, y + 2), (x + skew + w * 0.45, y + 2), (x + w * 0.18, y + h - 2), (x + 2, y + h - 2)]),
		t[0],
	)
	lines = ''.join(f'M{n(x + skew + w * k)},{n(y)}L{n(x + w * k)},{n(y + h)}' for k in (1 / 3, 2 / 3))
	return parts + stroke(lines + f'M{n(x + skew / 2)},{n(y + h / 2)}h{n(w)}', CRUST, 2, edge=0)


def sun(x, y, r, t):
	return ''.join(
		turn(d, x, y, stroke(f'M{x},{y - r - 5}V{y - r - 9}', t[1], 3.5)) for d in range(0, 360, 45)
	) + disc(x, y, r, t[1])


@icon('FacilitySolarFarm', 'power')
def solar(t, full):
	if not full:
		return sun(73, 23, 8, (0, STEEL[0])) + panel(12, 40, 54, t) + ground()
	return sun(70, 26, 10, GOLD) + panel(6, 14, 38, t) + panel(49, 48, 34, t) + panel(6, 48, 34, t) + ground()


def windmill(x, y, r, phase, t):
	parts = poly([(x - 2, y), (x + 2, y), (x + 4, 84), (x - 4, 84)], STEEL[0])
	for blade in range(3):
		parts += turn(
			phase + 120 * blade,
			x,
			y,
			path(f'M{x - 2},{y}L{n(x - r * 0.24)},{n(y - r * 0.4)}L{x},{y - r}L{x + 3.5},{y}Z', t[1]),
		)
	return parts + disc(x, y, 4.5, STEEL[0])


@icon('FacilityWindFarm', 'power')
def wind(t, full):
	if not full:
		return windmill(48, 40, 34, 15, t) + ground()
	return (
		windmill(22, 54, 20, 0, (0, t[2]))
		+ windmill(74, 54, 20, 0, (0, t[2]))
		+ windmill(48, 36, 32, 15, (0, t[1]))
		+ disc(48, 36, 5.5, GOLD[1])
		+ ground()
	)


@icon('FacilityGridBattery', 'power')
def grid_battery(t, full):
	def bank(x, y, w, h):
		parts = (
			rect(x + 6, y - 6, 8, 8, STEEL[0]) + rect(x + w - 14, y - 6, 8, 8, STEEL[0]) + rect(x, y, w, h, t[1], 3)
		)
		return parts + ''.join(flat(box(x + 5 + k * 6, y + 6, 3, h - 12), t[2]) for k in range(int((w - 8) / 6)))

	if not full:
		return bank(14, 42, 68, 42) + ground() + bolt(48, 62, 42, (0, '#ffffff'))
	return bank(20, 16, 56, 32) + bank(6, 50, 40, 34) + bank(50, 50, 40, 34) + ground() + bolt(48, 48, 62, GOLD)


def cooling_tower(x, half, t):
	side = 'M-.68,-2.4C-.5,-1.4 -.62,-.95 -1,0L1,0C.62,-.95 .5,-1.4 .68,-2.4Z'
	light = 'M-.5,-2.3C-.36,-1.4 -.45,-.9 -.74,-.06L-.4,-.06C-.2,-.9 -.18,-1.4 -.24,-2.3Z'
	parts = path(placed(side, x, 84, half), STEEL[1]) + flat(placed(light, x, 84, half), STEEL[0])
	return parts + path(round_(x, 84 - 2.4 * half, half * 0.68, 4), t[2])


@icon('FacilityNuclearPlant', 'power')
def nuclear(t, full):
	def dome(x, w, tint):
		return path(f'M{x - w / 2},84V60A{w / 2},{w / 2} 0 0 1 {x + w / 2},60V84Z', tint[1]) + stroke(
			arc(x, 60, w / 2 - 5, 200, 250), tint[0], 3, edge=0
		)

	if not full:
		return smoke(32, 17, 5.5) + cooling_tower(34, 24, t) + dome(74, 28, t) + ground()
	return (
		smoke(23, 21, 6)
		+ smoke(67, 21, 6)
		+ cooling_tower(26, 22, t)
		+ cooling_tower(70, 22, t)
		+ dome(48, 32, GOLD)
		+ rect(30, 70, 36, 14, t[1])
		+ ground()
	)


@icon('FacilityFusionPlant', 'power')
def fusion_plant(t, full):
	parts = ''
	if full:
		parts += (
			rect(6, 44, 20, 40, STEEL[1])
			+ rect(70, 44, 20, 40, STEEL[1])
			+ windows(9, 51, 1, 3, GOLD[1], 10, 7, 5)
			+ windows(80, 51, 1, 3, GOLD[1], 10, 7, 5)
		)
	parts += path('M12,84V52A36,36 0 0 1 84,52V84Z' if not full else 'M18,84V46A30,30 0 0 1 78,46V84Z', STEEL[2])
	y = 52 if not full else 48
	parts += stroke(round_(48, y, 22), t[1], 9)
	parts += ''.join(turn(d, 48, y, rect(44, y - 29, 8, 14, STEEL[0], 2)) for d in range(0, 360, 60 if full else 90))
	return parts + ground() + spark(48, y, 16 if full else 11, GOLD if full else (0, '#ffffff'), 8 if full else 4)


# --- Compute.


def chip(x, y, half, pins, t, die):
	parts = ''
	step = 2 * half / pins
	for side in range(0, 360, 90):
		legs = ''.join(
			rect(x - half + step * (k + 0.5) - 2.5, y - half - 9, 5, 12, STEEL[0], 0, 2) for k in range(pins)
		)
		parts += turn(side, x, y, legs)
	parts += rect(x - half, y - half, 2 * half, 2 * half, t[2], 3)
	return (
		parts
		+ rect(x - half * 0.58, y - half * 0.58, half * 1.16, half * 1.16, die[1], 2)
		+ flat(
			points(
				[
					(x - half * 0.48, y - half * 0.48),
					(x + half * 0.3, y - half * 0.48),
					(x - half * 0.48, y + half * 0.3),
				]
			),
			die[0],
		)
	)


@icon('SkillIntegratedCircuits', 'compute')
def circuits(t, full):
	if not full:
		return chip(48, 48, 23, 3, t, t)
	parts = chip(48, 48, 33, 5, t, GOLD)
	return parts + ''.join(flat(round_(48 + a, 48 + b, 3), t[1]) for a in (-26, 26) for b in (-26, 26))


@icon('SkillMachineLearning', 'compute')
def learning(t, full):
	layers = (
		[(14, (28, 48, 68)), (37, (14, 37, 59, 82)), (60, (14, 37, 59, 82)), (83, (34, 62))]
		if full
		else [(18, (30, 66)), (48, (18, 48, 78)), (78, (48,))]
	)
	parts = ''
	for (x0, left), (x1, right) in itertools.pairwise(layers):
		parts += stroke(''.join(f'M{x0},{a}L{x1},{b}' for a in left for b in right), STEEL[2], 2.5, edge=0)
	for index, (x, column) in enumerate(layers):
		last = index == len(layers) - 1
		tint = (GOLD if full else t)[1] if last else t[1] if index else STEEL[0]
		parts += ''.join(disc(x, y, 8 if full else 10, tint) for y in column)
	return parts


@icon('SkillAdvancedLithography', 'compute')
def lithography(t, full):
	light = GOLD if full else t
	parts = flat(points([(30, 12), (66, 12), (72, 44), (24, 44)]), light[2]) + flat(
		points([(24, 48), (72, 48), (53, 78), (43, 78)]), light[1]
	)
	parts += rect(20, 6, 56, 9, STEEL[1], 2) + ''.join(flat(box(x, 8, 5, 5), CRUST) for x in range(26, 70, 9))
	parts += path('M14,46Q48,30 82,46Q48,62 14,46Z', t[1]) + stroke('M26,44Q46,36 60,39', t[0], 3, edge=0)
	parts += path(round_(48, 80, 40, 10), STEEL[1])
	marks = ((22, 80), (32, 84), (32, 76), (64, 76), (64, 84), (74, 80), (48, 85)) if full else ()
	parts += ''.join(flat(box(x - 4, y - 2, 8, 4), t[1]) for x, y in marks)
	return parts + path(round_(48, 79, 8, 3), light[0], 0)


def wafer(x, y, r, good, t, lit):
	parts = disc(x, y, r, STEEL[1])
	step = r * 0.32
	cells = [(a, b) for b in range(-2, 3) for a in range(-2, 3) if abs(a) + abs(b) < 4]
	for index, (a, b) in enumerate(cells):
		tint = lit[1] if index % good == 0 else t[2]
		parts += flat(box(x + a * step - step * 0.41, y + b * step - step * 0.41, step * 0.82, step * 0.82), tint)
	return parts + poly([(x - 4, y + r + 1), (x, y + r - 6), (x + 4, y + r + 1)], CRUST, 0)


@icon('SkillChipFabrication', 'compute')
def fabrication(t, full):
	if not full:
		return wafer(48, 48, 40, 3, t, t)
	return wafer(48, 48, 42, 1, t, t) + chip(68, 68, 15, 3, t, GOLD)


@icon('SkillElectronicsAssembly', 'compute')
def assembly(t, full):
	parts = rect(6, 14, 84, 68, t[2], 5)
	traces = 'M14,28H30V40M14,70H26V60M82,26H64V36M82,70H66V60' + (
		'M48,20V30M48,76V66M82,48H70M14,48H26' if full else ''
	)
	parts += stroke(traces, (GOLD if full else t)[1], 3, edge=0)
	parts += rect(33, 34, 30, 28, STEEL[1], 2) + flat(box(37, 38, 22, 5), STEEL[0])
	if full:
		parts += rect(37, 38, 22, 20, GOLD[1], 1, 0)
		parts += ''.join(disc(x, y, 6, t[1]) for x, y in ((19, 26), (77, 26), (19, 70), (77, 70)))
		return parts + ''.join(rect(x, y, 10, 7, STEEL[0], 1, 2) for x, y in ((43, 17), (43, 72)))
	return parts + disc(20, 28, 6, t[1])


def rack(x, y, w, h, units, t, lamp):
	parts = rect(x, y, w, h, STEEL[2], 3)
	step = (h - 6) / units
	for unit in range(units):
		top = y + 4 + step * unit
		parts += flat(box(x + 4, top, w - 8, step - 3), t[1] if unit % 2 == 0 else STEEL[1])
		parts += flat(round_(x + w - 9, top + (step - 3) / 2, 2.4), lamp) + flat(
			box(x + 7, top + (step - 3) / 2 - 1, w * 0.35, 2.5), CRUST
		)
	return parts


@icon('SkillDataCentreOperation', 'compute')
def data_centre(t, full):
	if not full:
		return rack(26, 8, 44, 80, 5, t, '#ffffff')
	parts = (
		rack(6, 18, 36, 70, 5, t, GOLD[0])
		+ rack(54, 18, 36, 70, 5, t, GOLD[0])
		+ rack(26, 8, 44, 80, 5, t, '#ffffff')
	)
	return parts + poly([(48, 24), (68, 48), (56, 48), (56, 74), (40, 74), (40, 48), (28, 48)], GOLD[1])


@icon('FacilityPolysiliconPlant', 'compute')
def polysilicon(t, full):
	def reactor(x, w, top):
		jar = f'M{x},76V{top + w / 2}A{w / 2},{w / 2} 0 0 1 {x + w},{top + w / 2}V76'
		rods = f'M{n(x + w * 0.3)},76V{n(top + w * 0.42)}H{n(x + w * 0.7)}V76'
		parts = path(jar + 'Z', DARK) + stroke(rods, t[1], 5, edge=0) + stroke(jar, STEEL[0], 3)
		return parts + rect(x - 4, 73, w + 8, 11, STEEL[1], 1)

	def crystal(x, y, h, tint):
		w = h * 0.3
		left = [(x - w * 0.2, y - h), (x - w, y - h * 0.8), (x - w, y), (x + w * 0.1, y), (x + w * 0.1, y - h * 0.62)]
		right = [
			(x - w * 0.2, y - h),
			(x + w, y - h * 0.72),
			(x + w, y),
			(x + w * 0.1, y),
			(x + w * 0.1, y - h * 0.62),
		]
		return poly(left, tint[0], 2) + poly(right, tint[1], 2)

	if not full:
		return reactor(14, 44, 12) + ground() + crystal(78, 88, 30, t)
	return (
		reactor(9, 34, 10)
		+ reactor(53, 34, 10)
		+ ground()
		+ crystal(35, 89, 28, GOLD)
		+ crystal(61, 89, 28, GOLD)
		+ crystal(48, 89, 44, GOLD)
	)


@icon('FacilityChipFab', 'compute')
def chip_fab(t, full):
	parts = hall(6, 32, 84 if full else 64, 3 if full else 2, t[1]) + ground()
	return parts + (chip(48, 62, 22, 4, t, GOLD) if full else chip(62, 64, 17, 3, t, t))


@icon('FacilityElectronicsFactory', 'compute')
def electronics(t, full):
	def device(x, y, w, h, tint):
		parts = rect(x, y, w, h, t[1], 5) + rect(x + 5, y + 6, w - 10, h - 18, DARK, 1, 0)
		parts += stroke(f'M{x + 9},{n(y + h * 0.42)}h{n(w * 0.16)}l3,-7l5,12l3,-5h{n(w * 0.12)}', tint, 3, edge=0)
		return parts + flat(round_(x + w / 2, y + h - 6, 2.8), CRUST)

	parts = hall(6, 32, 84 if full else 64, 3 if full else 2, t[1]) + ground()
	if full:
		return (
			parts
			+ device(10, 42, 30, 46, GOLD[1])
			+ rect(46, 48, 42, 29, t[1], 3)
			+ rect(51, 53, 32, 19, GOLD[1], 1, 0)
			+ poly([(44, 78), (90, 78), (92, 88), (42, 88)], STEEL[0])
		)
	return parts + device(44, 38, 34, 50, t[0])


@icon('FacilityServerFarm', 'compute')
def server_farm(t, full):
	if not full:
		parts = rect(10, 26, 76, 58, STEEL[1], 2) + rect(18, 14, 20, 13, STEEL[2]) + rect(16, 34, 64, 50, DARK, 0, 0)
		return parts + rack(20, 40, 25, 44, 4, t, '#ffffff') + rack(51, 40, 25, 44, 4, t, '#ffffff') + ground()
	parts = rect(5, 24, 86, 60, STEEL[1], 2) + ''.join(
		rect(x, 10, 18, 15, t[1]) + flat(box(x + 4, 15, 10, 3), CRUST) for x in (11, 39, 67)
	)
	parts += rect(10, 30, 76, 54, DARK, 0, 0)
	return (
		parts
		+ ''.join(rack(x, 34, 17, 50, 6, t, GOLD[1]) for x in (12, 30.5, 49, 67.5))
		+ rect(5, 23, 86, 7, GOLD[1], 1)
		+ ground()
	)


@icon('FacilityAiLab', 'compute')
def ai_lab(t, full):
	def brain(y, s, tint):
		half = 'M0,-20C-8,-26 -18,-20 -17,-11C-26,-8 -26,6 -18,9C-16,20 -6,22 0,16Z'
		folds = 'M-17,-8Q-9,-8 -9,-1M-16,8Q-9,9 -7,4'
		side = path(placed(half, 48, y, s), tint[1]) + stroke(placed(folds, 48, y, s), tint[2], 2.5, edge=0)
		return side + flip(side)

	parts = ''
	if full:
		parts += (
			rect(5, 52, 20, 32, STEEL[1])
			+ rect(71, 52, 20, 32, STEEL[1])
			+ windows(10, 58, 1, 2, t[1], 11, 9, 6)
			+ windows(77, 58, 1, 2, t[1], 11, 9, 6)
		)
	parts += path('M14,68A34,36 0 0 1 82,68Z' if not full else 'M10,68A38,60 0 0 1 86,68Z', DARK) + stroke(
		'M14,68A34,36 0 0 1 82,68' if not full else 'M10,68A38,60 0 0 1 86,68', STEEL[0], 3, edge=0
	)
	parts += rect(8, 66, 80, 18, STEEL[1], 1) + rect(42, 71, 12, 13, t[2])
	return parts + ground() + (brain(42, 1.05, GOLD) if full else brain(54, 0.62, t))


# --- The pictures and their sheets.


def render(names):
	rows = math.ceil(2 * len(names) / COLUMNS)
	cells = ''
	for index, (name, full) in enumerate((name, full) for name in names for full in (False, True)):
		family, draw = ICONS[name]
		cells += move(PITCH * (index % COLUMNS), PITCH * (index // COLUMNS), draw(tones(ACCENTS[family]), full))
	cells = move((PITCH - SIZE) / 2, (PITCH - SIZE) / 2, cells)
	width, height = PITCH * COLUMNS, PITCH * rows
	with tempfile.TemporaryDirectory() as folder:
		drawing, picture = os.path.join(folder, 'icons.svg'), os.path.join(folder, 'icons.png')
		with open(drawing, 'w', encoding='utf-8') as file:
			file.write(
				f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
				f'viewBox="0 0 {width} {height}">{cells}</svg>'
			)
		subprocess.run(
			[
				'inkscape',
				drawing,
				'--export-type=png',
				f'--export-filename={picture}',
				f'--export-width={width * SCALE}',
			],
			check=True,
			capture_output=True,
		)
		sheet = Image.open(picture).convert('RGBA').resize((width, height), Image.Resampling.BOX)
	icons = {}
	for index in range(2 * len(names)):
		x, y = PITCH * (index % COLUMNS) + PITCH // 2, PITCH * (index // COLUMNS) + PITCH // 2
		name, reach = names[index // 2], PITCH // 2
		left, top, right, bottom = sheet.crop((x - reach, y - reach, x + reach, y + reach)).getchannel('A').getbbox()
		edge = (PITCH - SIZE) // 2
		left, top, right, bottom = left - edge, top - edge, PITCH - edge - right, PITCH - edge - bottom
		if min(left, top, right, bottom) < MARGIN:
			raise SystemExit(f'{name} is drawn past its margin: {left}, {top}, {right}, {bottom} clear')
		icons[name, index % 2 == 1] = sheet.crop((x - SIZE // 2, y - SIZE // 2, x + SIZE // 2, y + SIZE // 2))
	return icons


def contact_sheets(icons, folder):
	# Each item's start beside its full one, at the sizes the windows draw them, then twice the larger.
	os.makedirs(folder, exist_ok=True)
	font = ImageFont.load_default(13)
	names = list(ICONS)
	for name, sizes, columns in (('small', (48, 64), 5), ('large', (128,), 5)):
		cell_width, row = 2 * sum(sizes) + 8 * len(sizes) + 20, max(sizes) + 26
		sheet = Image.new('RGB', (cell_width * columns, row * math.ceil(len(names) / columns)), BASE)
		pen = ImageDraw.Draw(sheet)
		for index, item in enumerate(names):
			left, top = cell_width * (index % columns) + 8, row * (index // columns) + 4
			pen.text((left, top + max(sizes)), item, '#cdd6f4', font)
			for size in sizes:
				for full in (False, True):
					picture = icons[item, full].convert('RGBA').resize((size, size), Image.Resampling.BILINEAR)
					sheet.paste(picture, (left, top + max(sizes) - size), picture)
					left += size + 4
		sheet.save(os.path.join(folder, f'icons-{name}.png'))
		sheet.convert('L').save(os.path.join(folder, f'icons-{name}-grey.png'))


def main():
	icons = render(list(ICONS))
	os.makedirs(OUT, exist_ok=True)
	total = 0
	for (name, full), picture in icons.items():
		file = os.path.join(OUT, f'{name}-{"full" if full else "start"}.png')
		icons[name, full] = picture.quantize(COLOURS, Image.Quantize.LIBIMAGEQUANT, dither=Image.Dither.NONE)
		icons[name, full].save(file, optimize=True)
		total += os.path.getsize(file)
	print(f'{len(icons)} pictures, {total / 1024:.0f} KiB')
	if len(sys.argv) > 1:
		contact_sheets(icons, sys.argv[1])


if __name__ == '__main__':
	main()
