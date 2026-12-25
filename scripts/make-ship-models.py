# Writes Manifest's ship models, a ship for each hull in play, with Blender, headless, no window:
#
#   blender -b --factory-startup --python scripts/make-ship-models.py [-- ship ...]
#
# Each is written into the art source tree (docs/art-standards.md) with the library's materials it shares with the
# others, and its look file beside them in mods/manifest/looks (docs/client.md, "The helm"), its ports where its nozzles
# are modelled. A ship is centred on its hull's collision box (data/docks/hulls) and fills it, or is refused.
#
# Blender's axes: the nose along +Y, starboard +X, up +Z, which the exporter makes glTF's -Z, +X and +Y. Wear is in the
# vertex colours, which multiply the library material's base colour. The same script makes the same files.
#
# cabin-button, cabin-switch and cabin-lever are no ships: the button, the lamps' switch and the landing gear's lever that
# the game puts where a look file has them.
import math
import os
import random
import re
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector, noise

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
ART = os.path.join(ROOT, 'art', 'source')
HULLS = os.path.join(ROOT, 'data', 'docks', 'hulls')
LOOKS = os.path.join(ROOT, 'mods', 'manifest', 'looks')
GEAR = os.path.join(ROOT, 'data', 'docks', 'gear')
FPS = 24
GEAR_LAG = 0.2  # the share of the gear's clip by which its last legs start after its first
BOX_TOLERANCE = 1e-4  # metres between a model and its hull's box

# name: what it is, base colour (linear), metallic, roughness, opacity, emitted colour and its intensity in the HDR
# target's linear units. The glass is drawn by the engine's glass program, which takes the light it lets through
# (GLASS_TINT) and not a colour and an opacity.
MATERIALS = {
    'ship-paint-pale': (
        "The ships' hull paint, off white",
        (0.50, 0.485, 0.44), 0.0, 0.48, 1.0, None),
    'ship-paint-ochre': (
        "The ships' second paint, for what is to be seen: hatches, cranes and bands",
        (0.52, 0.23, 0.045), 0.0, 0.52, 1.0, None),
    'ship-steel': (
        "The ships' bare steel: frames, rails, engine blocks and, browned by the vertex colours, nozzles",
        (0.46, 0.45, 0.43), 0.4, 0.50, 1.0, None),  # part metal: with only the sun to mirror, all metal is near black
    'ship-composite-dark': (
        "The dark composite of the starter's nose and cabin",
        (0.06, 0.063, 0.07), 0.0, 0.65, 1.0, None),
    'ship-canopy-glass': (
        "The glass of canopies and bridges, a single sheet each, clear enough to fly by",
        (0.16, 0.20, 0.22), 0.0, 0.04, 0.10, None),
    'ship-window-lit': (
        "Lit windows and lamps, for a size to be read by; they light nothing",
        (0.30, 0.27, 0.20), 0.0, 0.20, 1.0, (1.0, 0.72, 0.38, 1.5)),
    'ship-cabin-light': (
        "The lamps and strips of a cabin, each put there by the game, which gives it its colour and glow (MeshComponent's emissiveScale)",
        (0.10, 0.09, 0.08), 0.0, 0.60, 1.0, (1.0, 1.0, 1.0, 1.0)),
}
PALE, OCHRE, STEEL, DARK, GLASS, LIT, _ = MATERIALS

# The starter's screens, black glass that gives the light of the document the game shows there (Jettison's
# docs/rendering.md, "A screen in the world"), each a material ship-screen-<place>: where on the dash, how wide. A face
# has its document's shape, 640 x 480 (4:3, which old video formats fit), about 320 x 240 pixels from the seat on a
# 2560 x 1440 frame (docs/client.md, "The left screen"). The faces are all one size; the sides stand SIDE_X off the middle.
SIDE_X = 0.42
SCREENS = {'left': -SIDE_X, 'centre': 0.0, 'right': SIDE_X}
SCREEN_WIDTH = 0.25
SCREEN_HEIGHT = SCREEN_WIDTH * 3 / 4
SCREEN_DROP = 0.004  # how far the screens sit below the dash face's middle, away from the brow
FRAME_MARGIN = 0.018  # the steel frame's width round a face
INSET_MARGIN = 0.0065  # the dark inset's, beyond a face
FRAME_FOOT = 0.0315  # the frame's width under a face, which holds the row of buttons
FRAME_FRONT = 0.018  # how far the insets stand out of the dash's face, the glass a millimetre more

# Each screen's buttons, one under each page's name at the foot of its document (ui/manifest/cabin-edge.rml), in the order
# of the names: the middle of the row below the glass, the width and height of a button's cap, how deep the cap is, half of
# it standing out, and the glowing lens let into it.
PAGES = ('Flight', 'Docking', 'Thrust', 'Stores', 'Scope', 'Map')
BUTTONS_BELOW = 0.0155
BUTTON_CAP = (0.034, 0.013, 0.022)
BUTTON_LENS = (0.026, 0.006, 0.002)
SCREEN_LIGHT = 1.0
MATERIALS.update({
    f'ship-screen-{place}': (
        f"The glass of the starter's {place} screen, black till the game shows a document there",
        (0.01, 0.01, 0.012), 0.0, 0.25, 1.0, (1.0, 1.0, 1.0, SCREEN_LIGHT))
    for place in SCREENS})
LENS = 'cabin-button-lens'
MATERIALS[LENS] = (
    "The lens in a button of a ship's cabin, warm as its light strips; the client scales its glow (MeshComponent's emissiveScale)",
    (0.07, 0.055, 0.04), 0.0, 0.35, 1.0, (1.0, 0.62, 0.28, 1.0))
GLASS_TINT = (0.97, 0.98, 0.985)

# The switch of a cabin's lamps: its rocker's width, height and depth, half of it standing out, the lens in its upper
# half, and the bezel about it.
SWITCH_ROCKER = (0.028, 0.050, 0.018)
SWITCH_LENS = (0.016, 0.005, 0.002)
SWITCH_BEZEL = (0.048, 0.074, 0.020)

# The lever of a ship's landing gear, from its pivot out: its shaft's length and radius, the wheel at its end, by its
# radius and width, the lens in the wheel's hub, and the bezel about it.
LEVER_SHAFT = (0.062, 0.0045)
LEVER_WHEEL = (0.016, 0.014)
LEVER_LENS = (0.012, 0.012, 0.003)
LEVER_BEZEL = (0.034, 0.090, 0.014)

# How brightly a lamp's fitting glows, in the HDR target's linear units, and a strip that only marks an edge.
LAMP_GLOW = 1.2
STRIP_GLOW = 0.1
PANEL_GLOW = 0.6  # a lit panel of the bulkhead behind the pilot
PANELS = 5
NOZZLE = 'nozzle'  # the steel, browned: a tint of it and no material, and so no draw, of its own
NOZZLE_TINT = (0.91, 0.82, 0.77)

# Faces meeting at less than this shade as one surface: a 45 degree chamfer does, a hexagon's corner does not.
SMOOTH_ANGLE = math.radians(50)

# The glowing bell in each nozzle (scripts/make-demo-models.py's nozzle), in radii of its port: how deep it goes, and a
# width its throat and sides are within there, which the hull's own nozzle must clear.
GLOW_DEPTH = 1.5
GLOW_THROAT = 0.67

PLATE = 0.86  # a clean plate's tint, below 1 so that its worn edges can be lighter
GROOVE = 0.22  # the tint between plates
NO_WEAR = {GLASS, LIT}
WORN, BLENDED = 1, 2  # a face's edge: its paint is chipped, or its tint runs into its neighbours'


def lerp(a, b, t):
	return a + (b - a) * t


def curve(points, t):
	# Straight between (t, value...) points sorted by t.
	if t <= points[0][0]:
		return points[0][1:]
	for p, q in zip(points, points[1:]):
		if t <= q[0]:
			k = (t - p[0]) / (q[0] - p[0])
			return tuple(lerp(a, b, k) for a, b in zip(p[1:], q[1:]))
	return points[-1][1:]


def aim(at, direction, up=(0, 0, 1)):
	# Local +Z along direction, at a place.
	z = Vector(direction).normalized()
	up = Vector(up)
	if abs(z.dot(up)) > 0.99:
		up = Vector((0, 1, 0))
	x = up.cross(z).normalized()
	y = z.cross(x)
	return Matrix.Translation(at) @ Matrix((x, y, z)).transposed().to_4x4()


def grey(value, warm=0.0):
	return (value * (1 + warm), value, value * (1 - warm))


class Part:
	# A piece of a ship: closed shells in a mesh of their own, so that one can be cut or mirrored alone.
	def __init__(self, materials):
		self.materials = materials
		self.bm = bmesh.new()
		self.layers()

	def layers(self):
		faces = self.bm.faces.layers
		self.tint = faces.float_vector.get('tint') or faces.float_vector.new('tint')
		self.edge = faces.int.get('edge') or faces.int.new('edge')

	def paint(self, faces, mat, tint=PLATE, edge=0):
		if not isinstance(tint, tuple):
			tint = grey(tint)
		if mat == NOZZLE:
			mat, tint = STEEL, tuple(a * b for a, b in zip(tint, NOZZLE_TINT))
		index = self.materials.index(mat)
		for f in faces:
			f.material_index = index
			f[self.tint] = tint
			f[self.edge] = edge
		return faces

	def shell(self, rings, mat, tint=PLATE, xf=None):
		# Rings of as many points each, closed round and capped at both ends: a ring of one point is a tip.
		bm = self.bm
		rows = [[bm.verts.new(xf @ Vector(p) if xf else p) for p in ring] for ring in rings]
		grid = []
		for a, b in zip(rows, rows[1:]):
			n = max(len(a), len(b))
			row = []
			for k in range(n):
				m = (k + 1) % n
				if len(a) == 1:
					face = (a[0], b[m], b[k])
				elif len(b) == 1:
					face = (a[k], a[m], b[0])
				else:
					face = (a[k], a[m], b[m], b[k])
				row.append(bm.faces.new(face))
			grid.append(row)
		self.caps = [bm.faces.new(r) for r in (rows[0], rows[-1]) if len(r) > 1]
		faces = [f for row in grid for f in row] + self.caps
		bmesh.ops.recalc_face_normals(bm, faces=faces)
		self.paint(faces, mat, tint)
		return grid

	def lathe(self, profile, segments, xf, mat, tint=PLATE, start=0.0):
		# (along local +Z, radius) pairs; a radius of 0 is a tip.
		rings = []
		for z, r in profile:
			if r == 0.0:
				rings.append([(0, 0, z)])
				continue
			ring = []
			for s in range(segments):
				a = start + 2 * math.pi * s / segments
				ring.append((r * math.cos(a), r * math.sin(a), z))
			rings.append(ring)
		return self.shell(rings, mat, tint, xf)

	def cylinder(self, p, q, r, mat, segments=12, tint=PLATE, bevel=0.0):
		p, q = Vector(p), Vector(q)
		h = (q - p).length
		b = bevel
		profile = [(0, r - b), (b, r), (h - b, r), (h, r - b)] if b else [(0, r), (h, r)]
		return self.lathe(profile, segments, aim(p, q - p), mat, tint)

	def box(self, at, size, mat, tint=PLATE, bevel=0.01, xf=None):
		# A chamfered box: six faces, twelve edges and eight corners.
		bm = self.bm
		m = (xf or Matrix()) @ Matrix.Translation(at)
		h = Vector(size) / 2
		if not bevel:
			ring = ((-h.x, -h.y), (h.x, -h.y), (h.x, h.y), (-h.x, h.y))
			self.shell([[(x, y, z) for x, y in ring] for z in (-h.z, h.z)], mat, tint, m)
			return
		b = min(bevel, 0.45 * min(size))
		verts = {}
		for sx in (-1, 1):
			for sy in (-1, 1):
				for sz in (-1, 1):
					s = (sx, sy, sz)
					for axis in range(3):
						p = Vector(s[i] * (h[i] - (0 if i == axis else b)) for i in range(3))
						verts[s, axis] = bm.verts.new(m @ p)
		sides, edges = [], []
		for axis in range(3):
			u, v = (axis + 1) % 3, (axis + 2) % 3
			for sign in (-1, 1):
				loop = []
				for su, sv in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
					s = [0, 0, 0]
					s[axis], s[u], s[v] = sign, su, sv
					loop.append(verts[tuple(s), axis])
				sides.append(bm.faces.new(loop if sign > 0 else loop[::-1]))
			for su in (-1, 1):
				for sv in (-1, 1):
					s0, s1 = [0, 0, 0], [0, 0, 0]
					s0[axis], s0[u], s0[v] = -1, su, sv
					s1[axis], s1[u], s1[v] = 1, su, sv
					s0, s1 = tuple(s0), tuple(s1)
					loop = [verts[s0, u], verts[s1, u], verts[s1, v], verts[s0, v]]
					edges.append(bm.faces.new(loop if su * sv < 0 else loop[::-1]))
		for sx in (-1, 1):
			for sy in (-1, 1):
				for sz in (-1, 1):
					s = (sx, sy, sz)
					loop = [verts[s, 0], verts[s, 1], verts[s, 2]]
					edges.append(bm.faces.new(loop if sx * sy * sz > 0 else loop[::-1]))
		if m.determinant() < 0:
			bmesh.ops.reverse_faces(bm, faces=sides + edges)
		self.paint(sides, mat, tint)
		self.paint(edges, mat, tint, 1)
		return sides

	def bar(self, p, q, width, depth, mat, up=(0, 0, 1), tint=PLATE, bevel=0.008):
		# A chamfered bar from p to q: its depth lies along up.
		p, q = Vector(p), Vector(q)
		xf = aim((p + q) / 2, q - p, up)
		return self.box((0, 0, 0), (width, depth, (q - p).length), mat, tint, bevel, xf)

	def prism(self, points, offset, mat, tint=PLATE):
		offset = Vector(offset)
		self.shell([[Vector(p) for p in points], [Vector(p) + offset for p in points]], mat, tint)

	def sheet(self, points, out, mat):
		# One face, towards out. A pane is one: the engine draws both of a glass face's sides, so that a closed pane
		# would tint and reflect twice.
		face = self.bm.faces.new([self.bm.verts.new(p) for p in points])
		face.normal_update()
		if face.normal.dot(out) < 0:
			face.normal_flip()
		self.paint([face], mat, 1.0)

	def tube(self, points, r, mat, segments=8, tint=PLATE, bend=0.0):
		# A pipe through points, its corners cut by bend.
		points = [Vector(p) for p in points]
		if bend:
			path = [points[0]]
			for a, b, c in zip(points, points[1:], points[2:]):
				i, o = (a - b).normalized(), (c - b).normalized()
				for t in (0.0, 0.35, 0.65, 1.0):
					path.append(b + i * bend * (1 - t) ** 2 + o * bend * t ** 2)
			points = path + [points[-1]]
		rings = []
		normal = None
		for k, p in enumerate(points):
			before = (p - points[k - 1]).normalized() if k else None
			after = (points[k + 1] - p).normalized() if k + 1 < len(points) else None
			along = ((before or after) + (after or before)).normalized()
			if normal is None:
				normal = along.orthogonal().normalized()
			normal = (normal - along * normal.dot(along)).normalized()
			side = along.cross(normal)
			spread = 1.0 if not (before and after) else 1 / max(0.5, along.dot(before))
			rings.append([p + (normal * math.cos(a) + side * math.sin(a)) * r * spread
			              for a in (2 * math.pi * s / segments for s in range(segments))])
		self.shell(rings, mat, tint)

	def torus(self, major, minor, xf, mat, segments=24, sides=8, tint=PLATE):
		bm = self.bm
		rows = []
		for s in range(segments):
			a = 2 * math.pi * s / segments
			rows.append([bm.verts.new(xf @ Vector(((major + minor * math.cos(b)) * math.cos(a),
			                                     (major + minor * math.cos(b)) * math.sin(a),
			                                     minor * math.sin(b))))
			             for b in (2 * math.pi * k / sides for k in range(sides))])
		faces = [bm.faces.new((rows[s][k], rows[(s + 1) % segments][k],
		                       rows[(s + 1) % segments][(k + 1) % sides], rows[s][(k + 1) % sides]))
		         for s in range(segments) for k in range(sides)]
		bmesh.ops.recalc_face_normals(bm, faces=faces)
		self.paint(faces, mat, tint)

	def plates(self, groups, gap, lift):
		# Raises each group of faces as a plate of its own, a groove of twice the gap between neighbours.
		for faces, mat, tint in groups:
			self.paint(faces, mat, tint)
			groove = bmesh.ops.inset_region(self.bm, faces=faces, thickness=gap, use_boundary=True,
			                                use_even_offset=True)['faces']
			self.paint(groove, mat, GROOVE)
			lip = bmesh.ops.inset_region(self.bm, faces=faces, thickness=lift, depth=lift,
			                             use_boundary=True, use_even_offset=True)['faces']
			self.paint(lip, mat, tint, 1)

	def to_object(self, name):
		mesh = bpy.data.meshes.new(name)
		self.bm.to_mesh(mesh)
		for mat in self.materials:
			mesh.materials.append(bpy.data.materials[mat])
		obj = bpy.data.objects.new(name, mesh)
		bpy.context.scene.collection.objects.link(obj)
		return obj

	def cut(self, cutter):
		# Takes the cutter's shells away from this part's, the cut faces in the cutter's materials.
		target, tool = self.to_object('target'), cutter.to_object('tool')
		modifier = target.modifiers.new('cut', 'BOOLEAN')
		modifier.operation, modifier.solver, modifier.object = 'DIFFERENCE', 'MANIFOLD', tool
		result = bpy.data.meshes.new_from_object(target.evaluated_get(bpy.context.evaluated_depsgraph_get()))
		self.bm.free()
		self.bm = bmesh.new()
		self.bm.from_mesh(result)
		self.layers()
		for obj in (target, tool):
			bpy.data.objects.remove(obj)


class Loft:
	# A hull's skin through cross-sections, whose flats and stations are known so that it can be plated.
	def __init__(self, part, stations, corners_at, segments=2, cell=0.0, mat=PALE):
		# corners_at(y) gives the section's corners (x, z, radius) clockwise from the top's starboard one. Its
		# flats are divided across into cells of about that width, for the wear to be drawn in.
		self.part, self.stations = part, stations
		cell = cell or 2 * abs(stations[1] - stations[0])
		middle = corners_at(stations[len(stations) // 2])
		wide = [(Vector(middle[j][:2]) - Vector(middle[(j + 1) % len(middle)][:2])).length for j in range(len(middle))]
		rings = []
		for y in stations:
			corners = corners_at(y)
			ring, self.flat_of = [], []
			n = len(corners)
			for j in range(n):
				b = Vector(corners[j][:2])
				a, c = Vector(corners[j - 1][:2]), Vector(corners[(j + 1) % n][:2])
				r = corners[j][2]
				i, o = (a - b).normalized(), (c - b).normalized()
				reach = min(r / math.tan(i.angle(o) / 2), 0.48 * (a - b).length, 0.48 * (c - b).length)
				for s in range(segments + 1):
					t = s / segments
					ring.append(b + i * reach * (1 - t) ** 2 + o * reach * t ** 2)
					self.flat_of.append((j - 1) % n if s < segments / 2 else j)
				d = Vector(corners[(j + 1) % n][:2])
				e = Vector(corners[(j + 2) % n][:2])
				ii, oo = (b - d).normalized(), (e - d).normalized()
				far = min(corners[(j + 1) % n][2] / math.tan(ii.angle(oo) / 2),
				          0.48 * (b - d).length, 0.48 * (e - d).length)
				start, end = b + o * reach, d + ii * far
				across = max(1, round(wide[j] / cell))
				for s in range(1, across):
					ring.append(start.lerp(end, s / across))
					self.flat_of.append(j)
			rings.append([(p.x, y, p.y) for p in ring])
		self.flats = len(corners)
		self.grid = part.shell(rings, mat)
		self.caps = part.caps

	def plate(self, lengths, gap, lift, rng_key, look, split=0.35, skip=(), breaks=()):
		# Plates of lengths (least, most) in stations; look(flat, y, rng) gives each its material and tint.
		groups = []
		count = len(self.grid)
		# Where every flat has a seam: a band of colour begins or ends there.
		stops = sorted({min(range(count + 1), key=lambda i: abs(self.stations[i] - y)) for y in breaks} | {count})
		for flat in range(self.flats):
			if flat in skip:
				rng = random.Random(f'{rng_key}-{flat}')
				for a in range(count):
					self.part.paint([self.grid[a][k] for k, f in enumerate(self.flat_of) if f == flat],
					                *look(flat, self.stations[a], rng))
				continue
			# The same seams either side: the flats mirror about the top, the last.
			twin = flat if flat == self.flats - 1 else min(flat, self.flats - 2 - flat)
			rng = random.Random(f'{rng_key}-{twin}')
			columns = [k for k, f in enumerate(self.flat_of) if f == flat]
			# A flat whose points run over the ring's end is in two pieces: join them in order.
			for k in range(1, len(columns)):
				if columns[k] != columns[k - 1] + 1:
					columns = columns[k:] + columns[:k]
					break
			if flat != twin:
				columns.reverse()
			i = 0
			while i < count:
				n = rng.randint(*lengths)
				stop = next(s for s in stops if s > i)
				if stop - i - n < lengths[0]:
					n = stop - i
				y = (self.stations[i] + self.stations[i + n]) / 2
				halves = [columns]
				if rng.random() < split and len(columns) > 3:
					m = len(columns) // 2
					halves = [columns[:m], columns[m:]]
				for half in halves:
					mat, tint = look(twin, y, rng)
					groups.append(([self.grid[a][k] for a in range(i, i + n) for k in half], mat, tint))
				i += n
		self.part.plates(groups, gap, lift)


def spread(a, b, step):
	n = max(1, round(abs(b - a) / step))
	return [lerp(a, b, k / n) for k in range(n + 1)]


def octagon(w, top, bottom, upper, lower, r):
	# Corners for Loft: half-width, the top's and bottom's heights, and the chamfers (across, down).
	most = 0.38 * (top - bottom)
	upper, lower = (upper[0], min(upper[1], most)), (lower[0], min(lower[1], most))
	half = [(w - upper[0], top, r), (w, top - upper[1], r), (w, bottom + lower[1], r),
	        (w - lower[0], bottom, r)]
	return half + [(-x, z, c) for x, z, c in reversed(half)]


def box_of(hull):
	with open(os.path.join(HULLS, hull + '.yaml')) as f:
		text = f.read()
	return Vector(float(re.search(rf'^{side}: ([\d.]+)$', text, re.M)[1]) for side in ('beam', 'length', 'height'))


# Where a berth's clamps bite, the same for every ship: this far fore and aft of its middle in shares of its length, and this
# far up in shares of its height, which is the dock's own (Dock::kClampGripHeight). Each ship says how far out its side is there.
GRIP_ALONG, GRIP_UP = 0.15, 0.34


def make_material(mat):
	_, colour, metallic, roughness, opacity, emitted = MATERIALS[mat]
	m = bpy.data.materials.new(mat)
	bsdf = m.node_tree.nodes['Principled BSDF']
	bsdf.inputs['Base Color'].default_value = (*colour, 1.0)
	bsdf.inputs['Metallic'].default_value = metallic
	bsdf.inputs['Roughness'].default_value = roughness
	bsdf.inputs['Alpha'].default_value = opacity
	if opacity < 1.0:
		m.surface_render_method = 'BLENDED'
	m.use_backface_culling = mat != GLASS
	if emitted:
		bsdf.inputs['Emission Color'].default_value = (*emitted[:3], 1.0)
		bsdf.inputs['Emission Strength'].default_value = emitted[3]
	return m


def write_model(name, clips=False):
	# All the scene's objects, as the model of the name, with the actions as its clips if it has any.
	folder = os.path.join(ART, 'models', 'ships', name)
	os.makedirs(folder, exist_ok=True)
	bpy.ops.export_scene.gltf(
	    filepath=os.path.join(folder, name + '.gltf'), export_format='GLTF_SEPARATE',
	    export_yup=True, export_apply=True, export_cameras=False, export_lights=False,
	    export_animations=clips, export_animation_mode='ACTIONS', export_optimize_animation_size=True,
	    export_texcoords=True, export_image_format='NONE',
	    export_vertex_color='ACTIVE', export_all_vertex_colors=False)


class Ship:
	def __init__(self, name, hull, materials, side):
		# hull is the dock hull it is drawn for, size that hull's collision box: beam, length, height.
		self.name, self.hull, self.size, self.materials = name, hull, box_of(hull), materials
		self.grip = (side, -GRIP_ALONG * self.size.y, (GRIP_UP - 0.5) * self.size.z)
		self.bm = bmesh.new()
		self.ports = []
		self.screens = {}
		self.buttons = []
		self.lamps = []
		self.glows = []
		self.switch = None
		self.lever = None
		self.legs = []
		self.gear_seconds = 0
		for mat in (*materials, *(m for m in MATERIALS if m.startswith('ship-screen'))):
			make_material(mat)

	def part(self):
		return Part(self.materials)

	def add(self, part, mirror=False, to=None):
		to = to or self.bm
		mesh = bpy.data.meshes.new('part')
		part.bm.to_mesh(mesh)
		to.from_mesh(mesh)
		if mirror:
			mesh.transform(Matrix.Diagonal((-1, 1, 1, 1)))
			mesh.flip_normals()
			to.from_mesh(mesh)
		bpy.data.meshes.remove(mesh)
		part.bm.free()

	def leg(self, name, pad, strut, top, travel, feet, mirror=False):
		# Landing gear: a pad that is drawn up by travel, and a strut from top, within the belly, that shortens with it, so
		# that it goes no further into the hull. feet are the soles, each (x, y, z, width, length).
		bms = []
		for part in (pad, strut):
			bms.append(bmesh.new())
			self.add(part, mirror, bms[-1])
		feet = [(side * x, y, z, w, l) for x, y, z, w, l in feet for side in ((1, -1) if mirror else (1,))]
		self.legs.append({'name': 'landing-gear-' + name, 'pad': bms[0], 'strut': bms[1], 'top': top, 'travel': travel,
		                  'feet': feet})

	def screen(self, place, corners):
		# A display's face, its corners from the picture's top left clockwise as it is looked at. It is a mesh of its own
		# with one material, which the engine needs to show a screen, and the only one with texture coordinates.
		mesh = bpy.data.meshes.new(f'{self.name}-screen-{place}')
		mesh.from_pydata([Vector(c) for c in corners], [], [(3, 2, 1, 0)])
		uv = mesh.uv_layers.new(name='UVMap').data
		for loop in mesh.loops:
			# Blender's V runs up the picture, which the exporter turns over to glTF's.
			uv[loop.index].uv = ((0, 1), (1, 1), (1, 0), (0, 0))[loop.vertex_index]
		mesh.materials.append(bpy.data.materials[f'ship-screen-{place}'])
		self.screens[place] = mesh

	def lamp(self, at, facing, along, width, glow, reach, always=False):
		# A light in the cabin: along is its fitting from end to end and width across that, or 0 for none to be seen;
		# reach is how far its light goes, or 0 for a strip that glows alone. One always lit is not the switch's.
		(self.glows if always else self.lamps).append(
		    {'at': at, 'facing': facing, 'along': along, 'width': width, 'glow': glow, 'reach': reach})

	def lamp_switch(self, part, face, x, y):
		# The lamps' switch on a face whose local +Z is outward and +Y up: its bezel here, its rocker the game's.
		depth = SWITCH_BEZEL[2]
		part.box((x, y, depth / 4), SWITCH_BEZEL, STEEL, 0.42, 0.005, face)
		self.switch = (face @ Vector((x, y, depth * 0.75)), face.to_3x3() @ Vector((0, 0, 1)))

	def gear_lever(self, part, face, x, y):
		# The landing gear's lever on a face as the switch is: its bezel here, its lever the game's.
		depth = LEVER_BEZEL[2]
		part.box((x, y, depth / 4), LEVER_BEZEL, STEEL, 0.42, 0.004, face)
		self.lever = (face @ Vector((x, y, depth * 0.75)), face.to_3x3() @ Vector((0, 0, 1)))

	def port(self, kind, at, direction, radius, mirror):
		for side in (1, -1) if mirror else (1,):
			self.ports.append({'kind': kind, 'at': (at[0] * side, at[1], at[2]),
			                   'direction': (direction[0] * side, direction[1], direction[2]),
			                   'radius': radius})

	def bell(self, part, mouth, direction, radius, length, mirror=False, kind='engine', segments=48,
	         throat=0.42, hoops=0, rows=6):
		# An open nozzle, its mouth's centre given and the way its exhaust goes. Its inner cone is not here:
		# it is a part that glows, from the throat to the mouth, which the port describes.
		d = Vector(direction).normalized()
		xf = aim(Vector(mouth) - d * length, d)
		wall = radius * 0.1  # the glowing bell's own wall is hidden in it

		def flare(t):
			return radius * (throat + (1 - throat) * math.sin(t * math.pi / 2) ** 0.8)

		shape = [(t * length, flare(t)) for t in ((k / rows) ** 1.3 for k in range(rows + 1))]
		# Its hoops are half rounds of its own outside, in place of the rows they cover.
		half = radius * 0.04
		middles = [lerp(0.3, 0.95, k / max(1, hoops - 1)) * length for k in range(hoops)]
		outer = [p for p in shape if all(abs(p[0] - m) > half * 1.3 for m in middles)]
		outer += [(m - half * math.cos(a), flare((m - half * math.cos(a)) / length) + half * math.sin(a))
		          for m in middles for a in (math.pi * k / 4 for k in range(5))]
		outer.sort()
		port = radius - wall
		inner = [(z, max(r - wall, port * GLOW_THROAT) if length - z < port * GLOW_DEPTH else r - wall)
		         for z, r in reversed(shape)]
		inner[-1] = (length * 0.04, inner[-1][1])
		back = length * -0.12
		profile = [(back, 0), (back, radius * throat * 0.8)] + outer + inner + [(length * 0.04, 0)]
		# Heat colours the metal: blue-grey by the throat, straw, then bare towards the lip.
		for row, (a, _), (b, _) in zip(part.lathe(profile, segments, xf, NOZZLE), profile, profile[1:]):
			part.paint(row, NOZZLE, curve([(0.0, 0.42, 0.46, 0.56), (0.35, 0.80, 0.62, 0.46), (0.7, 0.86, 0.80, 0.74),
			                               (1.0, 0.98, 0.96, 0.94)], (a + b) / 2 / length), BLENDED)
		self.port(kind, mouth, d, port, mirror)

	def jet(self, part, mouth, direction, radius, mirror=True, collar=True, segments=14):
		d = Vector(direction).normalized()
		length = radius * 1.9
		self.bell(part, mouth, d, radius, length, mirror, 'jet', segments, 0.45, rows=3)
		if collar:
			base = Vector(mouth) - d * length * 0.98
			part.lathe([(-radius * 0.5, radius * 1.05), (radius * 0.12, radius * 1.05),
			            (radius * 0.25, radius * 0.85), (radius * 0.25, radius * 0.2)], 12, aim(base, d),
			           STEEL, 0.6)

	def wear(self, mesh):
		# Grime, soot and chipped edges, as a colour to each corner of each face.
		size = self.size
		scale = 1.6 / max(1.0, size.y / 9.8) ** 0.6
		tint = mesh.attributes['tint'].data
		edge = mesh.attributes['edge'].data
		colours = mesh.color_attributes.new('base', 'FLOAT_COLOR', 'CORNER')
		painted = {i for i, mat in enumerate(self.materials) if mat.startswith('ship-paint')}
		seams = {v for p in mesh.polygons if edge[p.index].value == WORN and p.material_index in painted for v in p.vertices}
		blends = {}
		for p in mesh.polygons:
			if edge[p.index].value == BLENDED:
				for v in p.vertices:
					blends.setdefault(v, []).append(Vector(tint[p.index].vector))
		engines = [(Vector(p['at']), p['radius']) for p in self.ports]
		at_vertex = []
		for v in mesh.vertices:
			# Dirt is drawn out along the hull.
			blotch = noise.fractal(Vector((v.co.x, v.co.y * 0.45, v.co.z)) * scale * 1.5, 0.8, 2.1, 3)
			chip = noise.noise(v.co * scale * 4.3 + Vector((7.1, 3.3, 9.7)))
			low = max(0.0, -v.co.z / size.z - 0.05)
			soot = 0.0
			for at, radius in engines:
				# The soot lies on the hull about a nozzle, ahead of its mouth.
				soot = max(soot, 1 - (v.co - at).length / (radius * 4.2))
			at_vertex.append((blotch, chip, low, soot))
		for polygon in mesh.polygons:
			mat = self.materials[polygon.material_index]
			base = Vector(tint[polygon.index].vector)
			worn = edge[polygon.index].value == WORN
			for loop in polygon.loop_indices:
				vertex = mesh.loops[loop].vertex_index
				blotch, chip, low, soot = at_vertex[vertex]
				if edge[polygon.index].value == BLENDED:
					base = sum(blends[vertex], Vector((0, 0, 0))) / len(blends[vertex])
				colour = base
				if mat not in NO_WEAR:
					grime = min(1.0, max(0.0, 0.30 + 1.3 * blotch + 1.2 * low))
					if mat.startswith('ship-paint'):
						if worn:
							# Paint gone from an edge shows its primer; elsewhere it is only rubbed paler.
							base = Vector((0.30, 0.25, 0.21)) if chip > 0.2 else base * 1.15
						elif vertex in seams:
							grime = min(1.0, grime + 0.45)
					colour = base * (1 - 0.6 * max(0.0, soot))
					colour = Vector((colour.x * (1 - 0.32 * grime), colour.y * (1 - 0.38 * grime),
					                 colour.z * (1 - 0.46 * grime)))
				colours.data[loop].color = (*(min(1.0, max(0.0, c)) for c in colour), 1.0)
		mesh.color_attributes.active_color = colours

	def to_object(self, name, bm):
		mesh = bpy.data.meshes.new(name)
		bm.to_mesh(mesh)
		bm.free()
		for mat in self.materials:
			mesh.materials.append(bpy.data.materials[mat])
		self.wear(mesh)
		for layer in ('tint', 'edge'):
			mesh.attributes.remove(mesh.attributes[layer])
		mesh.shade_smooth()
		mesh.set_sharp_from_angle(angle=SMOOTH_ANGLE)
		obj = bpy.data.objects.new(name, mesh)
		bpy.context.scene.collection.objects.link(obj)
		obj.modifiers.new('normals', 'WEIGHTED_NORMAL').keep_sharp = True
		return obj

	def rig_gear(self):
		# The legs, on a bone for each pad and each strut, out as they rest, and the clip that puts them out.
		armature = bpy.data.armatures.new('landing-gear')
		rig = bpy.data.objects.new('landing-gear', armature)
		bpy.context.scene.collection.objects.link(rig)
		bpy.context.view_layer.objects.active = rig
		bpy.ops.object.mode_set(mode='EDIT')
		for leg in self.legs:
			for name in (leg['name'], leg['name'] + '-strut'):
				# Its own Y is the ship's up, and its head what the strut shortens towards.
				bone = armature.edit_bones.new(name)
				bone.head, bone.tail = (0, 0, leg['top']), (0, 0, leg['top'] + 1)
		bpy.ops.object.mode_set(mode='OBJECT')
		for leg in self.legs:
			for name, bm in ((leg['name'], leg['pad']), (leg['name'] + '-strut', leg['strut'])):
				obj = self.to_object(name + '-mesh', bm)
				obj.parent, obj.parent_type, obj.parent_bone = rig, 'BONE', name
				bpy.context.view_layer.update()
				obj.matrix_world = Matrix.Identity(4)
		rig.animation_data_create()
		rig.animation_data.action = bpy.data.actions.new('gear')
		frames = round(self.gear_seconds * FPS)
		for frame in range(frames + 1):
			for k, leg in enumerate(self.legs):
				late = GEAR_LAG * k / max(1, len(self.legs) - 1)
				t = min(1.0, max(0.0, (frame / frames - late) / (1 - GEAR_LAG)))
				up = leg['travel'] * (1 - t * t * (3 - 2 * t))
				length = leg['top'] - min(foot[2] for foot in leg['feet'])
				pad, strut = rig.pose.bones[leg['name']], rig.pose.bones[leg['name'] + '-strut']
				pad.location.y = up
				pad.keyframe_insert('location', frame=frame)
				strut.scale.y = (length - up) / length
				strut.keyframe_insert('scale', frame=frame)
		scene = bpy.context.scene
		scene.render.fps, scene.frame_start, scene.frame_end = FPS, 0, frames
		# Out, as the model is with no clip played.
		scene.frame_set(frames)

	def write_gear(self, belly):
		# The gear as the world has it (Jettison's Physics.PartsDefinition): a foot's box is from its sole up to the
		# lowest of the ship with its gear up, where the box of the hull without its legs ends (Travel::AttachSpace).
		os.makedirs(GEAR, exist_ok=True)
		with open(os.path.join(GEAR, self.hull + '.yaml'), 'w') as f:
			f.write("# Written by scripts/make-ship-models.py with the ship's model: its landing gear, which takes its clip's length,\n"
			        '# and its feet, up to the belly it lies on with the gear up.\n'
			        f'version: 1\nshape: {self.hull}-belly\nparts:\n  - name: gear\n    seconds: {self.gear_seconds:g}\n    shapes:\n')
			for x, y, z, w, l in (foot for leg in self.legs for foot in leg['feet']):
				f.write(f'      - {{offset: [{x:g}, {(z + belly) / 2:.4f}, {-y:g}], '
				        f'halfExtents: [{w / 2:g}, {(belly - z) / 2:.4f}, {l / 2:g}]}}\n')

	def export(self):
		pieces = [self.bm] + [leg[piece] for leg in self.legs for piece in ('pad', 'strut')]
		for bm in pieces:
			bmesh.ops.triangulate(bm, faces=bm.faces, quad_method='SHORT_EDGE')
			bmesh.ops.dissolve_degenerate(bm, dist=1e-5, edges=bm.edges)
			bmesh.ops.triangulate(bm, faces=bm.faces)
		if self.legs:
			self.write_gear(min([v.co.z for v in self.bm.verts]
			                    + [v.co.z + leg['travel'] for leg in self.legs for v in leg['pad'].verts]))
		for axis, side in enumerate(self.size):
			at = [v.co[axis] for bm in pieces for v in bm.verts]
			if abs(min(at) + side / 2) > BOX_TOLERANCE or abs(max(at) - side / 2) > BOX_TOLERANCE:
				raise ValueError(f'{self.name} runs from {min(at)} to {max(at)} on axis {axis}; its hull is {side}')
		for other in list(bpy.data.objects):
			bpy.data.objects.remove(other)
		# The glass is a mesh of its own: one transparent part would keep the engine from drawing the rest by meshlets.
		glass = self.materials.index(GLASS)
		for name, is_glass in ((self.name, False), (self.name + '-glass', True)):
			bm = self.bm.copy()
			bmesh.ops.delete(bm, geom=[f for f in bm.faces if (f.material_index == glass) != is_glass], context='FACES')
			self.to_object(name, bm)
		if self.legs:
			self.rig_gear()
		for mesh in self.screens.values():
			bpy.context.scene.collection.objects.link(bpy.data.objects.new(mesh.name, mesh))
		self.bm.free()
		write_model(self.name, clips=bool(self.legs))

		# Blender's axes to the engine's, in metres or in shares of the ship's length.
		def engine(v, scale=1.0):
			return '[' + ', '.join(f'{round(c * scale, 5) + 0.0:g}' for c in (v[0], v[2], -v[1])) + ']'

		share = 1 / self.size.y
		with open(os.path.join(LOOKS, self.hull + '.yaml'), 'w') as f:
			f.write('version: 1\n# Written by scripts/make-ship-models.py with its model; default.yaml says what each field is.\n'
			        f'model: models/ships/{self.name}/{self.name}.glb\nmodelLength: {self.size.y:g}\n'
			        f'grip: {engine(self.grip, share)}\n')
			if self.screens:
				f.write(f"screens: [{', '.join(self.screens)}]\n")
			if self.buttons:
				f.write('buttons:\n')
				for place, page, at, facing in self.buttons:
					f.write(f"  - {{screen: {place.capitalize()}, page: {page}, at: {engine(at, share)}, "
					        f"facing: {engine(facing)}}}\n")
			for name, lamps in (('lamps', self.lamps), ('glows', self.glows)):
				if lamps:
					f.write(f'{name}:\n')
				for p in lamps:
					f.write(f"  - {{at: {engine(p['at'], share)}, facing: {engine(Vector(p['facing']).normalized())}, "
					        f"along: {engine(p['along'], share)}, width: {p['width'] * share:.5f}, glow: {p['glow']:g}, "
					        f"reach: {p['reach'] * share:.5f}}}\n")
			at, facing = self.switch
			f.write(f'lampSwitch: {{at: {engine(at, share)}, facing: {engine(facing)}}}\n')
			if self.lever:
				at, facing = self.lever
				f.write(f'gearLever: {{at: {engine(at, share)}, facing: {engine(facing)}}}\n')
			f.write('ports:\n')
			for p in self.ports:
				f.write(f"  - {{at: {engine(p['at'], share)}, exhaust: {engine(p['direction'])}, "
				        f"radius: {p['radius'] * share:.5f}, kind: {p['kind'].capitalize()}}}\n")


def plate_tint(rng, base=PLATE, spread_by=0.06, odd=0.10):
	# A plate's tint: near the base, and now and then one that was replaced or has aged apart.
	value = base + rng.uniform(-spread_by, spread_by)
	if rng.random() < odd:
		value -= rng.uniform(0.08, 0.16)
	return grey(value, rng.uniform(-0.015, 0.03))


def corrugated(part, at, size, mat, tint, waves, depth, frame, doors=True):
	# A cargo container, long in Y: a corrugated skin in a frame of posts and rails, doors at its stern end.
	x, y, z = (s / 2 for s in size)
	c = Vector(at)
	inset = frame * 0.3
	ix, iy = x - inset, y - inset
	outline = []

	def side(a, b, count):
		a, b = Vector(a), Vector(b)
		along = (b - a) / count
		inward = Vector((-along.y, along.x)).normalized() * depth
		for k in range(count):
			for t, into in ((0.1, 0), (0.4, 0), (0.55, 1), (0.95, 1)):
				outline.append(a + along * (k + t) + inward * into)

	across = max(2, round(waves * size[0] / size[1]))
	side((-ix, -iy), (ix, -iy), across)
	side((ix, -iy), (ix, iy), waves)
	side((ix, iy), (-ix, iy), across)
	side((-ix, iy), (-ix, -iy), waves)
	part.shell([[(c.x + p.x, c.y + p.y, c.z + h) for p in outline] for h in (-z + inset, z - inset)], mat, tint)
	post = tuple(t * 0.82 for t in tint)
	b = frame * 0.18
	for sx in (-1, 1):
		for sy in (-1, 1):
			part.box(c + Vector((sx * (x - frame / 2), sy * (y - frame / 2), 0)), (frame, frame, 2 * z), mat, post, b)
		for sz in (-1, 1):
			part.box(c + Vector((sx * (x - frame / 2), 0, sz * (z - frame / 2))),
			         (frame * 0.9, 2 * y - 2 * frame, frame * 0.96), mat, post, 0)
	for sy in (-1, 1):
		for sz in (-1, 1):
			part.box(c + Vector((0, sy * (y - frame / 2), sz * (z - frame / 2))),
			         (2 * x - 2 * frame, frame * 0.9, frame * 0.96), mat, post, 0)
	if doors:
		for k in (-0.55, -0.2, 0.2, 0.55):
			part.cylinder(c + Vector((k * x, -y + inset * 0.6, -z + frame)),
			              c + Vector((k * x, -y + inset * 0.6, z - frame)), frame * 0.16, STEEL, 6)


def rungs(part, foot, head, width_axis, width, count, r, out):
	# A ladder of bent rungs up a wall: out is how far, and which way, they stand from it.
	foot, head, across, out = Vector(foot), Vector(head), Vector(width_axis) * width / 2, Vector(out)
	for k in range(count):
		p = foot.lerp(head, k / max(1, count - 1))
		if count > 8:  # a long ladder is seen from too far for round rungs
			part.tube([p - across, p - across + out, p + across + out, p + across], r, STEEL, 4, 0.7)
			continue
		part.tube([p - across, p - across + out, p + across + out, p + across], r, STEEL, 6, 0.7,
		          bend=out.length * 0.4)


def greebles(part, rng, corner, u, v, count, least, most, height, mats, bevel=0.12):
	# Boxes strewn over a rectangle, as housings and junctions are: corner, its two sides and its count.
	corner, u, v = Vector(corner), Vector(u), Vector(v)
	out = u.cross(v).normalized()
	xf = Matrix((u.normalized(), out.cross(u.normalized()), out)).transposed().to_4x4()
	placed = []
	for _ in range(count):
		a, b = rng.uniform(least, most), rng.uniform(least, most)
		s, t = rng.uniform(a / 2, u.length - a / 2), rng.uniform(b / 2, v.length - b / 2)
		h = rng.uniform(0.35, 1.0) * height
		if any(abs(s - q[0]) < (a + q[2]) / 2 and abs(t - q[1]) < (b + q[3]) / 2 for q in placed):
			continue
		placed.append((s, t, a, b))
		at = corner + u.normalized() * s + v.normalized() * t
		part.box((0, 0, 0), (a, b, 2 * h), rng.choice(mats), plate_tint(rng, 0.7), min(a, b, h) * bevel,
		         Matrix.Translation(at) @ xf)


def cabinets(part, rng, first, last, up, modules, height):
	# Equipment in a row on a wall that faces astern: cabinets of one or two modules on a rail, a conduit along them.
	first, last, up = Vector(first), Vector(last), Vector(up)
	along = (last - first) / modules
	k = 0
	while k < modules:
		n = min(rng.choice((1, 1, 2)), modules - k)
		xf = Matrix((along.normalized(), up.cross(along).normalized(), up)).transposed().to_4x4()
		part.box((0, 0, 0), (along.length * n - 0.14, 0.9 if n == 1 else 1.2, height), STEEL if n == 2 else PALE,
		         plate_tint(rng, 0.68), 0.05, Matrix.Translation(first + along * (k + n / 2)) @ xf)
		k += n
	for s in (-1, 1):
		part.bar(first + up * s * height * 0.58, last + up * s * height * 0.58, 0.14, 0.34, STEEL, (0, 1, 0), 0.5, 0)


def vent(part, at, size, xf, slats, mat=STEEL, tint=0.6):
	# A louvred panel in the local XY plane, its slats across X, standing on local +Z.
	m = Matrix.Translation(at) @ xf
	w, h, d = size
	f = min(w, h) * 0.07
	part.box((0, 0, 0), (w * 0.97, h * 0.97, d * 0.5), PALE, 0.10, 0, m)
	for s in (-1, 1):
		part.box((s * (w - f) / 2, 0, 0), (f, h, d * 1.5), mat, tint, f * 0.2, m)
		part.box((0, s * (h - f * 1.1) / 2, 0), (w - 1.2 * f, f, d * 1.35), mat, tint, f * 0.2, m)
	pitch = (h - 2 * f) / slats
	for k in range(slats):
		y = -h / 2 + f + pitch * (k + 0.5)
		tilt = m @ Matrix.Translation((0, y, d * 0.35)) @ Matrix.Rotation(0.6, 4, 'X')
		part.box((0, 0, 0), (w - 1.5 * f, pitch * 0.75, d * 0.18), mat, tint, 0, tilt)


def railing(part, points, height=1.1, step=1.6, r=0.035, up=(0, 0, 1)):
	# A guard rail, waist high, its posts a stride apart: the measure of a large ship.
	points, up = [Vector(p) for p in points], Vector(up)
	for leg, (a, b) in enumerate(zip(points, points[1:])):
		n = max(1, round((b - a).length / step))
		for k in range(1 if leg else 0, n + 1):
			p = a.lerp(b, k / n)
			part.cylinder(p - up * r, p + up * (height + r * 0.4), r * 1.1, STEEL, 4, 0.8)
		for h in (0.5, 1.0):
			# Past the corner by a rail's width, so that two legs' rails overlap there.
			over = (b - a).normalized() * r * 0.8
			part.cylinder(a - over + up * height * h, b + over + up * height * h, r, STEEL, 4, 0.8)


def window_row(part, first, last, count, size, out, frame=True):
	# Cabin windows in a row, each in a frame of its own; out is the way they face.
	first, last = Vector(first), Vector(last)
	for k in range(count):
		p = first.lerp(last, k / max(1, count - 1))
		m = aim(p, out)
		w, h = size
		if frame:
			part.box((0, 0, 0), (w * 1.35, h * 1.3, w * 0.30), STEEL, 0.45, w * 0.06, m)
		part.box((0, 0, w * 0.06), (w, h, w * 0.28), LIT, 1.0, w * 0.04 if frame else 0, m)


def airlock(part, at, out, height=2.2):
	# A door a person walks through, in its frame, with a lamp over it.
	m = aim(at, out)
	w = height * 0.5
	part.box((0, 0, 0), (w * 1.5, height * 1.2, height * 0.12), STEEL, 0.5, height * 0.02, m)
	part.box((0, 0, height * 0.03), (w, height, height * 0.10), OCHRE, 0.8, height * 0.03, m)
	part.box((0, height * 0.22, height * 0.06), (w * 0.4, w * 0.4, height * 0.07), LIT, 1.0, height * 0.01, m)


def foot(ship, name, at, top, belly, pad, r):
	# A landing leg either side: a piston to a pad whose sole is at the given place, drawn up to the belly over it.
	x, y, z = at
	part, sole = ship.part(), ship.part()
	sole.box((x, y, z + pad * 0.07), (pad, pad, pad * 0.14), STEEL, 0.6, pad * 0.03)
	part.cylinder((x, y, z + pad * 0.1), (x, y, top), r * 0.7, STEEL, 12, 0.95)
	part.cylinder((x, y, lerp(z, top, 0.45)), (x, y, top + r * 0.3), r, PALE, 12, 0.7, r * 0.1)
	sole.torus(r * 0.85, r * 0.22, Matrix.Translation((x, y, z + pad * 0.16)), STEEL, 12, 4, 0.5)
	for s in (-1, 1):
		part.cylinder((x, y + s * pad * 0.9, top), (x, y + s * r * 0.8, lerp(z, top, 0.4)), r * 0.3, STEEL, 6, 0.7)
	ship.leg(name, sole, part, top, belly - (z + pad * 0.16 + r * 0.22), [(x, y, z, pad, pad)], mirror=True)


def dish(part, at, direction, r):
	m = aim(at, direction)
	back = [(r * 0.45 * (t * t) - r * 0.03, r * t) for t in (0.15, 0.5, 0.8, 1.0)]
	face = [(z + r * 0.05, d * 0.985) for z, d in reversed(back)]
	part.lathe([(-r * 0.12, 0), (-r * 0.12, r * 0.12)] + back + face + [(r * 0.02, 0)], 16, m, PALE, 0.95)
	tip = m @ Vector((0, 0, r * 0.55))
	for k in range(3):
		a = 2 * math.pi * k / 3
		part.cylinder(m @ Vector((r * 0.8 * math.cos(a), r * 0.8 * math.sin(a), r * 0.28)), tip, r * 0.025, STEEL, 4)
	part.cylinder(tip - (m.to_3x3() @ Vector((0, 0, r * 0.08))), tip + (m.to_3x3() @ Vector((0, 0, r * 0.06))), r * 0.08, STEEL, 8)


def jet_block(ship, part, centre, size, radius, ways):
	# A cluster's housing, and a jet out of each face named: its way and how far the face stands from the centre.
	part.box(centre, size, PALE, 0.84, min(size) * 0.14)
	part.box(centre, (size[0] * 1.06, size[1] * 0.36, size[2] * 0.62), STEEL, 0.55, min(size) * 0.05)
	for way in ways:
		d = Vector(way)
		reach = sum(abs(d[i]) * size[i] / 2 for i in range(3)) + radius * 1.8
		ship.jet(part, Vector(centre) + d * reach, way, radius, segments=12)


def wheelhouse(ship, part, plan, sill, head, rake, glazed, post, pane=1.5, roof=0.5, seat=None, gear=False):
	# A bridge: plan is its walls' feet clockwise from above, a wall of glass where glazed says so, leaning by
	# rake in to its middle, under lamps in its deckhead. The one the ship is flown from has the pilot's eye at the
	# seat, starboard and ahead, before consoles, the first of them, ahead, with the lamps' switch.
	n = len(plan)
	middle = sum((Vector(p) for p in plan), Vector((0, 0))) / n
	foot_at = [Vector((*p, sill)) for p in plan]
	head_at = [Vector((*(middle + (Vector(p) - middle) * (1 - rake)), head)) for p in plan]
	for k in range(n):
		a, b, c, d = foot_at[k], foot_at[(k + 1) % n], head_at[(k + 1) % n], head_at[k]
		out = (b - a).cross(d - a).normalized()
		if out.dot((a + b) / 2 - Vector((*middle, sill))) < 0:
			out = -out
		if glazed[k]:
			count = max(1, round((b - a).length / pane))
			for i in range(count):
				s, t = (i + 0.02) / count, (i + 0.98) / count
				part.sheet([a.lerp(b, s), a.lerp(b, t), d.lerp(c, t), d.lerp(c, s)], out, GLASS)
			for i in range(1, count):
				part.bar(a.lerp(b, i / count), d.lerp(c, i / count), post * 0.7, post, STEEL, out, 0.45, post * 0.1)
		else:
			part.prism([a, b, c, d], -out * post * 0.6, PALE, 0.82)
			# Lit panels behind the pilot are what the windows show from outside. They light nothing.
			for i in range(PANELS if seat else 0):
				s = (i + 0.5) / PANELS
				ship.lamp(a.lerp(b, s).lerp(d.lerp(c, s), 0.62) - out * (post * 0.6 + 0.003), -out, (b - a) * 0.8 / PANELS,
				          (d - a).length * 0.4, PANEL_GLOW, 0)
		part.bar(a, d, post * 1.4, post * 1.3, STEEL, out, 0.5, post * 0.15)
	def spread_out(points, by, z):
		return [Vector((*(middle + (p.xy - middle) * by), z)) for p in points]
	part.shell([spread_out(foot_at, 1.0, sill - roof), spread_out(foot_at, 1.03, sill - roof * 0.6),
	            spread_out(foot_at, 1.03, sill)], PALE, 0.8)
	part.shell([spread_out(head_at, 1.03, head - post * 0.4), spread_out(head_at, 1.06, head + roof * 0.3),
	            spread_out(head_at, 1.04, head + roof * 0.75), spread_out(head_at, 0.97, head + roof)], PALE, 0.86)
	# The lamps are over the pilot, or in the middle of a cab, so that they are out of the eye's way ahead.
	height = head - sill
	half = max(abs(p.x - middle.x) for p in foot_at) * (1 - rake)
	deckhead = head - post * 0.4
	for x in (-0.5, 0.0, 0.5) if seat else (0.0,):
		at = Vector((middle.x + x * half, seat[1] + 0.1 if seat else middle.y, deckhead))
		size = Vector((half * (0.3 if seat else 0.8), height * 0.25, height * 0.03))
		part.box(at, size + Vector((height * 0.05, height * 0.05, 0)), STEEL, 0.5, height * 0.008)
		ship.lamp(at - Vector((0, 0, size.z / 2 + 0.002)), (0, 0, -1), (size.x, 0, 0), size.y, LAMP_GLOW,
		          height * (2.2 if seat else 1.1))
	if seat:
		# What the deck throws back of them, on the deckhead before the pilot.
		ship.lamp((seat[0], seat[1] + height * 0.4, sill + height * 0.35), (0, 0, 1), (half, 0, 0), 0, 0, height * 0.9)
	for k in range(n if seat else 0):
		if not glazed[k]:
			continue
		a, b = (Vector((*(middle + (p.xy - middle) * 0.80), sill + 0.1 * roof)) for p in (foot_at[k], foot_at[(k + 1) % n]))
		part.bar(a.lerp(b, 0.08), a.lerp(b, 0.92), height * 0.3, height * 0.5, PALE, (0, 0, 1), 0.12, post * 0.2)
		# A strip of instruments along its side towards the seat, never off, and what they light of it, from over the edge.
		# That light goes straight down, so that none of the glass, which leans in over it, mirrors it to the seat.
		along = (b - a).normalized()
		out = Vector((-along.y, along.x, 0))
		if out.dot((a + b) / 2 - Vector((*middle, a.z))) > 0:
			out = -out
		edge = (a + b) / 2 + out * height * 0.15 + Vector((0, 0, height * 0.25))
		up = (out + Vector((0, 0, 1))).normalized()
		ship.lamp(edge + out * 0.004 - Vector((0, 0, height * 0.05)), out, (b - a) * 0.6, height * 0.008, STRIP_GLOW, 0, always=True)
		ship.lamp(edge + (out + Vector((0, 0, 1))) * height * 0.35, (0, 0, -1), (b - a) * 0.6, 0, 0, height * 0.9, always=True)
		if k == 0:
			ship.lamp_switch(part, aim(edge + Vector((seat[0] - edge.x - 0.3, 0, 0)), up), 0, 0)
			if gear:
				ship.gear_lever(part, aim(edge + Vector((seat[0] - edge.x + 0.3, 0, 0)), up), 0, 0)


def tank(part, p, q, r, mat, tint, segments=24, straps=0):
	# A pressure vessel with domed ends, held by straps.
	p, q = Vector(p), Vector(q)
	length = (q - p).length
	e = r * 0.6
	arc = [(e * (1 - math.cos(a)), r * math.sin(a)) for a in (0.35, 0.75, 1.15, math.pi / 2)]
	part.lathe([(0, 0)] + arc + [(length - z, d) for z, d in reversed(arc)] + [(length, 0)], segments, aim(p, q - p), mat, tint)
	for k in range(straps):
		part.torus(r, r * 0.045, aim(p.lerp(q, (k + 1) / (straps + 1)), q - p), STEEL, segments, 4, 0.55)


def crate(part, at, size, mat, tint, outer=0, top=False):
	# A container of a large stack: corrugated only in the flank that is seen, by the sign of outer.
	x, y, z = (s / 2 for s in size)
	c = Vector(at)
	if not outer:
		part.box(c, size, mat, tint, 0.06 if top else 0)
	else:
		s, waves = outer, 7
		outline = [(-x * s, y), (-x * s, -y)]
		for k in range(waves):
			for t, into in ((0.0, 0), (0.45, 0), (0.55, 1), (0.95, 1)):
				outline.append((s * (x - 0.1 * into), lerp(-y, y, (k + t) / waves)))
		outline.append((s * x, y))
		part.shell([[(c.x + p, c.y + q, c.z + h) for p, q in outline] for h in (-z + 0.02, z - 0.02)], mat, tint)
		rail = tuple(t * 0.85 for t in tint)
		part.box(c + Vector((s * (x - 0.06), 0, z - 0.11)), (0.2, 2 * y - 0.4, 0.2), mat, rail, 0)
		for h in (-1, 1):
			part.box(c + Vector((s * (x - 0.06), h * (y - 0.09), 0)), (0.22, 0.22, 2 * z - 0.02), mat, rail, 0)
	if top:
		for k in range(3):
			part.box(c + Vector((0, lerp(-y, y, (k + 0.5) / 3), z)), (2 * x - 0.5, y * 0.4, 0.12), mat,
			         tuple(t * 1.08 for t in tint), 0)


def engine_mount(ship, part, mouth, radius, length, hull_y, mirror, segments=48, hoops=4):
	# A bell, its thrust ring and the rams that swing it, on a wall at hull_y that faces astern.
	x, y, z = mouth
	ship.bell(part, mouth, (0, -1, 0), radius, length, mirror=mirror, segments=segments, throat=0.36, hoops=hoops)
	stern = aim((x, hull_y, z), (0, -1, 0))
	gap = hull_y - y - length
	part.lathe([(-radius * 0.1, radius * 0.86), (gap * 0.7, radius * 0.86), (gap, radius * 0.76), (gap, radius * 0.45),
	            (-radius * 0.1, radius * 0.45)], 24, stern, STEEL, 0.55)
	part.torus(radius * 0.82, radius * 0.045, stern @ Matrix.Translation((0, 0, gap * 0.85)), STEEL, 24, 4, 0.75)
	hub = Vector((x, hull_y - gap, z))
	for k in range(4):
		a = math.pi / 4 + math.pi / 2 * k
		d = Vector((math.cos(a), 0, math.sin(a))) * radius
		part.cylinder(hub + d * 0.8 + Vector((0, gap * 0.1, 0)), hub + d * 0.80 - Vector((0, length * 0.22, 0)),
		              radius * 0.06, STEEL, 8, 0.7)
		part.cylinder(hub + d * 0.80 - Vector((0, length * 0.2, 0)), hub + d * 0.86 - Vector((0, length * 0.46, 0)),
		              radius * 0.036, STEEL, 8, 0.95)
		e = Vector((math.cos(a + 0.5), 0, math.sin(a + 0.5))) * radius
		part.tube([hub + e * 0.7 + Vector((0, gap * 0.1, 0)), hub + e * 0.74 - Vector((0, length * 0.18, 0)),
		           hub + e * 0.66 - Vector((0, length * 0.28, 0))], radius * 0.045, NOZZLE, 6, 0.9, radius * 0.05)


def radiator(part, root, length, width, tilt, pitch, thick):
	# A finned panel from its root outwards to starboard, turned up by tilt.
	m = Matrix.Translation(root) @ Matrix.Rotation(-tilt, 4, 'Y')
	part.box((length * 0.51, 0, 0), (length * 0.98, width, thick), PALE, (0.12, 0.125, 0.14), 0, m)
	for x in spread(pitch * 0.6, length - pitch * 0.6, pitch):
		part.box((x, 0, 0), (pitch * 0.15, width * 1.01, thick * 2.2), STEEL, 0.65, 0, m)
	for k in (-0.5, 0.0, 0.5):
		part.box((length * 0.505, k * width, 0), (length * 1.01, width * 0.022, thick * 2.6), PALE, 0.8, thick * 0.2, m)


def tier(part, w, fore, aft, low, high, tint=PLATE):
	# A storey of a deckhouse, its forward corners cut back, under a lip of roof.
	cut = min(w * 0.35, (fore - aft) * 0.3)
	plan = [(w, aft), (w, fore - cut), (w - cut, fore), (cut - w, fore), (-w, fore - cut), (-w, aft)]
	lip = (high - low) * 0.08
	part.shell([[(x, y, z) for x, y in plan] for z in (low, high - lip)], PALE, tint)
	mid = (fore + aft) / 2
	part.shell([[(x * (1 + k * lip / w), mid + (y - mid) * (1 + 2 * k * lip / (fore - aft)), z) for x, y in plan]
	            for k, z in ((1.0, high - lip), (1.4, high - lip * 0.6), (1.4, high - lip * 0.1), (0.8, high + lip * 0.3))],
	           PALE, tint * 0.93)
	# Seams in its walls, as ribs: a frame every few metres.
	n = max(2, round((fore - cut - aft) / 3.2))
	for k in range(n + 1):
		y = lerp(aft + 0.3, fore - cut - 0.2, k / n)
		for s in (-1, 1):
			part.box((s * w, y, (low + high) / 2), (0.12, 0.14, high - low - lip), PALE, tint * 0.85, 0)


# The pilots' eyes, starboard, ahead and up in metres: the seats of mods/manifest/cameras.
STARTER_EYE = (0.0, 2.50, 0.52)
TRADER_EYE = (0.0, 20.60, 4.93)
FREIGHTER_EYE = (0.756, 49.596, 10.548)
CARRIER_EYE = (0.90, 97.40, 23.26)


def make_starter():
	# 6.4 x 9.8 x 1.8 m: a cab, an open hold with its containers, and an engine nacelle either side.
	ship = Ship('starter-a', 'hull-lone-trader-starter', [PALE, OCHRE, STEEL, DARK, GLASS], side=2.93)
	gap, lift = 0.005, 0.007

	cab = [(1.2, 1.16, 0.40, -0.68), (3.0, 1.14, 0.38, -0.67), (3.9, 1.04, 0.29, -0.62),
	       (4.35, 0.90, 0.155, -0.55), (4.62, 0.78, 0.04, -0.475)]

	def cab_corners(y):
		w, top, bottom = curve(cab, y)
		return octagon(w, top, bottom, (0.17, 0.15), (0.26, 0.24), 0.05)

	def cab_look(flat, y, rng):
		if flat == 3:
			return PALE, plate_tint(rng, 0.5)
		return PALE, plate_tint(rng, 0.66 if flat == 2 else PLATE)

	part = ship.part()
	Loft(part, spread(4.62, 1.2, 0.18), cab_corners).plate((2, 5), gap, lift, 'cab', cab_look)
	well = ship.part()
	plan = [(0.46, 3.94), (0.74, 3.42), (0.74, 1.78)]
	plan += [(-x, y) for x, y in reversed(plan)]
	well.shell([[(x, y, z) for x, y in plan] for z in (-0.5, 1.0)], DARK, 0.9)
	part.cut(well)
	ship.add(part)

	# The hold, its bay open above.
	hold = [(-3.5, 1.40, 0.56, -0.60), (-3.3, 1.46, 0.62, -0.68), (1.35, 1.46, 0.62, -0.68),
	        (1.7, 1.22, 0.44, -0.66)]

	def hold_corners(y):
		w, top, bottom = curve(hold, y)
		return octagon(w, top, bottom, (0.12, 0.12), (0.24, 0.24), 0.04)

	def hold_look(flat, y, rng):
		return PALE, plate_tint(rng, 0.5 if flat == 3 else 0.84)

	part = ship.part()
	Loft(part, spread(1.7, -3.5, 0.3), hold_corners).plate((2, 4), gap, lift, 'hold', hold_look)
	bay = ship.part()
	bay.box((0, -1.0, 0.28), (2.42, 3.9, 1.44), STEEL, 0.4, 0.03)
	part.cut(bay)
	ship.add(part)

	rng = random.Random('starter-cargo')
	part = ship.part()
	for y in spread(0.85, -2.85, 0.31):
		part.box((0, y, -0.425), (2.4, 0.07, 0.05), STEEL, 0.5, 0.01)
	cargo = [((0.30, 0.36, 0.40), PALE), ((0.62, 0.34, 0.26), PALE), ((0.80, 0.80, 0.80), PALE),
	         ((0.85, 0.85, 0.85), OCHRE), ((0.36, 0.42, 0.36), PALE)]
	slots = [(x, y) for y in (0.28, -1.0, -2.28) for x in (-0.6, 0.6)]
	for k, (x, y) in enumerate(slots):
		if k == 3:
			continue
		tint, mat = cargo[k if k < 3 else k - 1]
		corrugated(part, (x, y, 0.07), (1.14, 1.2, 0.94), mat, tint, 6, 0.026, 0.07)
		for s in (-0.3, 0.3):
			part.box((x, y + s, 0.545), (1.16, 0.045, 0.02), DARK, 0.9, 0)
	# One slot's load is drums, a size anyone knows, under a net's bars.
	for dx in (-0.29, 0.29):
		for dy in (-0.29, 0.29):
			c = (0.6 + dx, -1.0 + dy)
			tint = (0.34, 0.42, 0.50) if dx * dy > 0 else (0.72, 0.70, 0.66)
			part.lathe([(0, 0.26), (0.02, 0.28), (0.28, 0.28), (0.3, 0.29), (0.32, 0.28), (0.57, 0.28), (0.59, 0.29),
			            (0.61, 0.28), (0.86, 0.28), (0.88, 0.285), (0.88, 0.265), (0.865, 0.26)], 14,
			           Matrix.Translation((*c, -0.4)), PALE, tint)
			part.cylinder((c[0] + 0.14, c[1], 0.46), (c[0] + 0.14, c[1], 0.485), 0.035, STEEL, 10)
	# Hoops over the bay, and the rails they stand on.
	for y in (0.85, -0.36, -1.64, -2.85):
		part.tube([(-1.31, y, 0.58), (-1.31, y, 0.72), (1.31, y, 0.72), (1.31, y, 0.58)], 0.028, STEEL, 8, 0.8, 0.13)
		for s in (-1, 1):
			part.box((s * 1.31, y, 0.625), (0.11, 0.16, 0.036), STEEL, 0.7, 0.006)
	ship.add(part)
	part = ship.part()
	part.tube([(0.62, 0.85, 0.72), (0.62, -2.85, 0.72)], 0.02, STEEL, 8, 0.8)
	part.bar((1.235, 0.95, 0.597), (1.235, -2.95, 0.597), 0.053, 0.07, OCHRE, tint=0.8)
	ship.add(part, mirror=True)

	# The tail: a loading door between the engines, its hinges, latches and lamps.
	part = ship.part()
	rng = random.Random('starter-tail')
	part.box((0, -3.5, 0.0), (2.30, 0.10, 0.94), STEEL, 0.55, 0.02)
	part.box((0, -3.55, 0.02), (2.06, 0.08, 0.78), OCHRE, 0.84, 0.02)
	for x in (-0.68, 0.0, 0.68):
		part.box((x, -3.59, 0.02), (0.56, 0.035, 0.62), OCHRE, plate_tint(rng, 0.78), 0.014)
	for x in (-0.34, 0.34):
		part.cylinder((x, -3.615, -0.36), (x, -3.615, 0.40), 0.016, STEEL, 8)
		for z in (-0.28, 0.0, 0.3):
			part.box((x, -3.60, z), (0.08, 0.05, 0.05), STEEL, 0.7, 0.008)
		part.box((x + 0.07, -3.63, -0.06), (0.17, 0.02, 0.035), STEEL, 0.8, 0.006)
	for x in (-0.8, -0.27, 0.27, 0.8):
		part.cylinder((x - 0.11, -3.57, -0.43), (x + 0.11, -3.57, -0.43), 0.035, STEEL, 12, 0.7)
	# The sill's warning stripes.
	for k in range(15):
		x = -0.98 + 0.14 * k
		part.prism([(x - 0.07, -3.553, 0.418), (x, -3.553, 0.418), (x + 0.03, -3.553, 0.462), (x - 0.04, -3.553, 0.462)],
		           (0, 0.02, 0), OCHRE if k % 2 else DARK, 0.95)
	ship.add(part)
	part = ship.part()
	lamp = aim((1.24, -3.52, 0.33), (0, -1, 0))
	part.lathe([(-0.05, 0.075), (0.06, 0.075), (0.06, 0.062), (0.02, 0.035), (0.02, 0)], 20, lamp, STEEL, 0.9)
	part.lathe([(0.035, 0.06), (0.05, 0.06), (0.056, 0)], 20, lamp, GLASS, 1.0)
	rungs(part, (1.24, -3.47, -0.42), (1.24, -3.47, 0.12), (1, 0, 0), 0.17, 3, 0.011, (0, -0.10, 0))
	ship.add(part, mirror=True)

	# A nacelle: a tank's dome in its open front, the engine astern.
	cx = 2.32
	nacelle = [(-3.98, 0.47, 0.46, -0.48), (-3.6, 0.57, 0.57, -0.59), (-3.2, 0.60, 0.60, -0.62),
	           (1.5, 0.60, 0.60, -0.62), (1.95, 0.55, 0.55, -0.57), (2.15, 0.49, 0.49, -0.51)]

	def nacelle_corners(y):
		w, top, bottom = curve(nacelle, y)
		return [(x + cx, z, r) for x, z, r in octagon(w, top, bottom, (0.2, 0.2), (0.2, 0.2), 0.07)]

	def nacelle_look(flat, y, rng):
		if y < -3.2:
			return STEEL, plate_tint(rng, 0.62)
		if 1.0 < y < 1.75:
			return OCHRE, plate_tint(rng)
		return PALE, plate_tint(rng, 0.62 if flat == 3 else PLATE)

	part = ship.part()
	skin = Loft(part, spread(2.15, -3.98, 0.28), nacelle_corners)
	skin.plate((2, 5), gap, lift, 'nacelle', nacelle_look, 0.15, breaks=(1.75, 1.0, -3.2))
	part.paint(skin.caps, STEEL, 0.55)
	mouth = ship.part()
	mouth.lathe([(0, 0.39), (0.5, 0.42)], 48, aim((cx, 1.8, -0.01), (0, 1, 0)), DARK, 0.9)
	part.cut(mouth)
	ship.add(part, mirror=True)
	part = ship.part()
	front = aim((cx, 1.7, -0.01), (0, 1, 0))
	part.lathe([(0, 0.34)] + [(0.1 + 0.55 * math.sin(a), 0.34 * math.cos(a))
	                         for a in (math.pi / 2 * k / 7 for k in range(7))] + [(0.65, 0)], 28, front, STEEL, 0.85)
	part.torus(0.345, 0.018, front @ Matrix.Translation((0, 0, 0.16)), STEEL, 28, 6, 0.6)
	for k in range(6):
		a = math.pi / 3 * (k + 0.5)
		d = Vector((math.cos(a), 0, math.sin(a)))
		hub = Vector((cx, 1.95, -0.01))
		part.bar(hub + d * 0.33, hub + d * 0.42, 0.05, 0.09, STEEL, (0, 1, 0), 0.6)
	part.cylinder((cx, 2.33, -0.01), (cx, 2.40, -0.01), 0.05, STEEL, 12, 0.7, 0.01)
	part.tube([(cx, 2.38, -0.01), (cx, 2.42, -0.01), (cx, 2.42, -0.22), (cx, 2.0, -0.42)], 0.02, STEEL, 8, 0.6, 0.03)

	# The engine: a thrust ring, the gimbal's rams and pipes, and the bell.
	stern = aim((cx, -3.9, -0.01), (0, -1, 0))
	part.lathe([(0, 0.40), (0.14, 0.40), (0.17, 0.37), (0.17, 0.24), (0, 0.24)], 36, stern, STEEL, 0.6)
	part.torus(0.39, 0.022, stern @ Matrix.Translation((0, 0, 0.12)), STEEL, 36, 6, 0.7)
	ship.bell(part, (cx, -4.9, -0.01), (0, -1, 0), 0.51, 0.86, mirror=True, throat=0.36, hoops=4)
	for k in range(4):
		a = math.pi / 4 + math.pi / 2 * k
		d = Vector((math.cos(a), 0, math.sin(a)))
		hub = Vector((cx, 0, -0.01))
		part.cylinder(hub + d * 0.38 + Vector((0, -4.0, 0)), hub + d * 0.40 + Vector((0, -4.22, 0)), 0.03, STEEL, 10, 0.7)
		part.cylinder(hub + d * 0.40 + Vector((0, -4.2, 0)), hub + d * 0.415 + Vector((0, -4.42, 0)), 0.018, STEEL, 10, 0.95)
	for a in (0.1, 1.45, 3.3, 4.5):
		d = Vector((math.cos(a), 0, math.sin(a)))
		hub = Vector((cx, 0, -0.01))
		part.tube([hub + d * 0.34 + Vector((0, -4.0, 0)), hub + d * 0.36 + Vector((0, -4.14, 0)),
		           hub + d * 0.315 + Vector((0, -4.20, 0))], 0.022, NOZZLE, 6, 0.9, 0.02)

	# A radiator on the nacelle's flank, and vents above.
	part.box((2.925, -1.35, -0.01), (0.07, 2.5, 0.66), STEEL, 0.5, 0.015)
	for z in (-0.34, 0.32):
		part.box((2.965, -1.35, z), (0.10, 2.54, 0.05), PALE, 0.8, 0.01)
	for y in (-2.6, -1.77, -0.93, -0.1):
		part.box((2.965, y, -0.01), (0.10, 0.05, 0.64), PALE, 0.8, 0.01)
	for bay in (-2.185, -1.35, -0.515):
		for y in spread(bay - 0.35, bay + 0.35, 0.05):
			part.bar((2.975, y, -0.30), (2.975, y, 0.28), 0.06, 0.008, DARK, (0.35, 1, 0), 1.0, 0)
	flat_up = Matrix.Rotation(math.pi / 2, 4, 'Z')
	vent(part, (cx, 0.55, 0.605), (0.5, 0.42, 0.03), flat_up, 8)
	vent(part, (cx, -2.75, 0.605), (0.62, 0.5, 0.03), flat_up, 10)
	for y in (-0.6, -1.3):
		part.box((cx, y, 0.608), (0.46, 0.5, 0.024), PALE, 0.8, 0.012)
		for dx in (-0.18, 0.18):
			part.box((cx + dx, y + 0.2, 0.622), (0.05, 0.035, 0.02), STEEL, 0.8, 0.004)
	rungs(part, (cx + 0.0, 0.05, 0.6), (cx, 1.3, 0.6), (1, 0, 0), 0.3, 2, 0.012, (0, 0, 0.06))

	# Stern jets: out, up and down.
	part.box((2.95, -3.32, -0.01), (0.25, 0.46, 0.46), PALE, 0.84, 0.05)
	part.box((2.95, -3.32, -0.01), (0.265, 0.20, 0.30), STEEL, 0.6, 0.02)
	ship.jet(part, (3.2, -3.32, -0.01), (1, 0, 0), 0.068)
	ship.jet(part, (2.99, -3.32, 0.345), (0, 0, 1), 0.068)
	ship.jet(part, (2.99, -3.32, -0.365), (0, 0, -1), 0.068)
	# Bow jets: out, up and down, beside the cab.
	part.box((1.17, 3.28, -0.17), (0.36, 0.62, 0.34), PALE, 0.84, 0.06)
	part.box((1.17, 3.28, -0.17), (0.385, 0.22, 0.24), STEEL, 0.6, 0.02)
	ship.jet(part, (1.475, 3.28, -0.17), (1, 0, 0), 0.062)
	ship.jet(part, (1.25, 3.28, 0.115), (0, 0, 1), 0.062)
	ship.jet(part, (1.25, 3.28, -0.455), (0, 0, -1), 0.062)
	# The braking jets are on the nacelles, abaft the pilot's eye, so that their light stays out of it.
	part.box((2.96, 1.46, -0.01), (0.22, 0.62, 0.34), OCHRE, 0.84, 0.05)
	part.box((2.96, 1.40, -0.01), (0.235, 0.26, 0.22), STEEL, 0.6, 0.02)
	ship.jet(part, (2.99, 1.895, -0.01), (0, 1, 0), 0.068)

	# Between the hold and the nacelle: pylons, a deck, pipes and gas bottles.
	for y in (1.0, -1.05, -3.0):
		part.box((1.59, y, 0.02), (0.44, 0.34, 0.36), PALE, 0.72, 0.04)
	part.box((1.59, -1.0, -0.30), (0.40, 4.3, 0.05), STEEL, 0.45, 0.01)
	part.tube([(1.52, 1.3, 0.14), (1.52, -3.2, 0.14)], 0.035, STEEL, 10, 0.75)
	part.tube([(1.65, 1.3, 0.10), (1.65, -2.5, 0.10), (1.65, -2.7, -0.1), (1.8, -2.75, -0.1)], 0.025, OCHRE, 8, 0.8, 0.08)
	for y in (0.02, -1.95):
		part.lathe([(-0.42, 0)] + [(-0.32 - 0.1 * math.cos(a), 0.11 * math.sin(a)) for a in (0.5, 1.0, 1.57)]
		           + [(0.32 + 0.1 * math.cos(a), 0.11 * math.sin(a)) for a in (1.57, 1.0, 0.5)] + [(0.42, 0)], 12,
		           aim((1.59, y, -0.08), (0, 1, 0)), PALE, 0.95)
		for dy in (-0.2, 0.2):
			part.torus(0.113, 0.01, aim((1.59, y + dy, -0.08), (0, 1, 0)), STEEL, 12, 4, 0.6)

	ship.add(part, mirror=True)

	# The landing gear: a skid under each nacelle and a pad under the cab, whose floor its strut stays below.
	skid, strut = ship.part(), ship.part()
	skid.bar((cx, 1.15, -0.875), (cx, -2.95, -0.875), 0.17, 0.05, STEEL, tint=0.62, bevel=0.012)
	skid.bar((cx, 1.14, -0.872), (cx, 1.42, -0.76), 0.16, 0.04, STEEL, tint=0.62)
	skid.bar((cx, -2.94, -0.872), (cx, -3.14, -0.80), 0.16, 0.04, STEEL, tint=0.62)
	for y in (0.8, -0.9, -2.6):
		strut.cylinder((cx, y, -0.58), (cx, y, -0.86), 0.045, STEEL, 10, 0.9)
		strut.cylinder((cx, y, -0.56), (cx, y, -0.73), 0.065, PALE, 10, 0.7, 0.01)
		strut.cylinder((cx, y - 0.24, -0.6), (cx, y - 0.03, -0.84), 0.02, STEEL, 8, 0.7)
	ship.leg('skids', skid, strut, -0.56, 0.215, [(cx, -0.9, -0.9, 0.17, 4.1)], mirror=True)
	pad, strut = ship.part(), ship.part()
	pad.box((0, 3.45, -0.875), (0.42, 0.5, 0.05), STEEL, 0.62, 0.015)
	strut.cylinder((0, 3.45, -0.6), (0, 3.45, -0.86), 0.05, STEEL, 14, 0.9)
	strut.cylinder((0, 3.45, -0.58), (0, 3.45, -0.74), 0.075, PALE, 14, 0.7, 0.01)
	for s in (-1, 1):
		strut.cylinder((s * 0.16, 3.2, -0.62), (s * 0.04, 3.42, -0.84), 0.02, STEEL, 8, 0.7)
	ship.leg('nose', pad, strut, -0.58, 0.19, [(0, 3.45, -0.9, 0.42, 0.5)])
	ship.gear_seconds = 2.5
	part = ship.part()
	# Under the hold: a hatch, two vents and the conduits between them.
	part.box((0, -1.2, -0.685), (1.1, 1.3, 0.04), PALE, 0.62, 0.014)
	for s in (-1, 1):
		part.box((s * 0.40, -0.62, -0.705), (0.1, 0.07, 0.03), STEEL, 0.7, 0.006)
		part.box((s * 0.40, -1.78, -0.705), (0.1, 0.07, 0.03), STEEL, 0.7, 0.006)
		part.tube([(s * 0.82, 1.0, -0.66), (s * 0.82, 1.0, -0.71), (s * 0.82, -2.9, -0.71), (s * 0.82, -2.9, -0.66)], 0.024, STEEL, 8, 0.7, 0.03)
		vent(part, (s * 0.42, -2.6, -0.69), (0.5, 0.4, 0.03), Matrix.Rotation(math.pi, 4, 'X'), 7)
	# A frame across the stern that ties the nacelles, with the aerials on it.
	for y in (-3.06, -3.26):
		part.tube([(-cx, y, 0.58), (-cx, y, 0.79), (cx, y, 0.79), (cx, y, 0.58)], 0.032, STEEL, 8, 0.8, 0.12)
	for x in spread(-2.1, 2.1, 0.42):
		part.cylinder((x, -3.06, 0.79), (x, -3.26, 0.79), 0.016, STEEL, 8, 0.7)
	for s in (-1, 1):
		part.box((s * cx, -3.16, 0.61), (0.16, 0.34, 0.04), STEEL, 0.7, 0.008)
		part.tube([(s * 1.39, -3.16, 0.60), (s * 1.39, -3.16, 0.79)], 0.026, STEEL, 8, 0.8)
	part.lathe([(0, 0.12), (0.03, 0.12)] + [(0.03 + 0.075 * math.sin(a), 0.11 * math.cos(a))
	           for a in (math.pi / 2 * k / 6 for k in range(6))] + [(0.105, 0)], 24,
	           Matrix.Translation((0.55, -3.16, 0.795)), PALE, 0.95)
	part.box((0.55, -3.16, 0.79), (0.22, 0.24, 0.02), STEEL, 0.7, 0.005)
	part.box((-0.7, -3.16, 0.82), (0.16, 0.2, 0.09), PALE, 0.75, 0.012)
	for x in (-0.95, -1.1):
		part.cylinder((x, -3.06, 0.79), (x, -3.06, 0.89), 0.008, STEEL, 6)
	ship.add(part)

	# The canopy: panes in a frame of bars.
	a = [(0.50, 4.02, 0.262), (0.82, 3.44, 0.342), (0.82, 2.45, 0.385), (0.82, 1.72, 0.395)]
	t = [(0.43, 3.16, 0.85), (0.46, 2.45, 0.872), (0.46, 1.88, 0.84)]
	a, t = [Vector(p) for p in a], [Vector(p) for p in t]

	def port_side(p):
		return Vector((-p.x, p.y, p.z))

	def pane(part, *points):
		part.sheet(points, Vector((0, 0, 1)), GLASS)

	part = ship.part()
	pane(part, a[0], a[1], t[0])
	pane(part, a[1], a[2], t[1], t[0])
	pane(part, a[2], a[3], t[2], t[1])
	for p, q, w in ((a[0], a[1], 0.05), (a[1], a[2], 0.05), (a[2], a[3], 0.05), (a[0], t[0], 0.045),
	                (a[1], t[0], 0.035), (a[2], t[1], 0.05), (a[3], t[2], 0.05), (t[0], t[1], 0.045),
	                (t[1], t[2], 0.045)):
		part.bar(p, q, w, 0.045, STEEL, (0.5, 0.1, 0.8), 0.55, 0.01)
	part.tube([(0.94, 3.1, 0.33), (0.94, 3.1, 0.42), (0.94, 2.0, 0.45), (0.94, 2.0, 0.37)], 0.013, STEEL, 8, 0.8, 0.05)
	for y in (2.3, 1.95):
		part.box((0.86, y, 0.40), (0.07, 0.11, 0.05), STEEL, 0.7, 0.01)
	rungs(part, (1.135, 2.62, -0.36), (1.135, 2.62, 0.14), (0, 1, 0), 0.3, 3, 0.013, (0.075, 0, 0))
	ship.add(part, mirror=True)
	part = ship.part()
	pane(part, a[0], port_side(a[0]), port_side(t[0]), t[0])
	pane(part, t[0], port_side(t[0]), port_side(t[1]), t[1])
	part.prism([Vector((s * p.x * 0.98, p.y, p.z - 0.004)) for s, p in ((1, t[1]), (-1, t[1]), (-1, t[2]), (1, t[2]))],
	           (0, 0, -0.03), PALE, 0.84)
	for p in (a[0], t[0], t[1], t[2]):
		part.bar(p, port_side(p), 0.05, 0.045, STEEL, (0, 0.3, 1), 0.55, 0.01)
	rear = [(0.82, 1.75, 0.36), (0.46, 1.90, 0.845)]
	fair = [(1.0, 1.30, 0.50), (0.52, 1.02, 0.655)]
	low = [(0.82, 1.75, 0.2), (1.0, 1.30, 0.2)]
	part.shell([[low[0], rear[0], rear[1]] + [(-x, y, z) for x, y, z in (rear[1], rear[0], low[0])],
	            [low[1], fair[0], fair[1]] + [(-x, y, z) for x, y, z in (fair[1], fair[0], low[1])]], PALE, 0.84)
	part.box((0, 0, 0), (0.46, 0.36, 0.03), OCHRE, 0.8, 0.012,
	         Matrix.Translation((0, 1.44, 0.747)) @ Matrix.Rotation(math.atan2(0.19, 0.88), 4, 'X'))
	ship.add(part)

	# The cabin: a seat, side consoles and a dash of three screens, whose buttons the game puts in their frames.
	part = ship.part()
	part.box((0, 2.48, -0.28), (0.50, 0.52, 0.10), DARK, 1.6, 0.04)
	part.bar((0, 2.26, -0.26), (0, 2.14, 0.36), 0.48, 0.11, DARK, (0, 1, 0), 1.6, 0.04)
	part.bar((0, 2.13, 0.40), (0, 2.11, 0.60), 0.26, 0.09, DARK, (0, 1, 0), 1.8, 0.03)
	part.box((0, 2.42, -0.42), (0.3, 0.4, 0.2), STEEL, 0.4, 0.02)
	for s in (-1, 1):
		part.bar((s * 0.23, 2.24, -0.2), (s * 0.23, 2.16, 0.28), 0.07, 0.18, DARK, (0, 1, 0), 1.3, 0.03)
		part.box((s * 0.585, 2.85, -0.27), (0.29, 1.15, 0.45), DARK, 1.4, 0.02)
		part.box((s * 0.585, 2.95, -0.04), (0.22, 0.7, 0.025), STEEL, 0.35, 0.008)
		part.cylinder((s * 0.585, 3.0, -0.04), (s * 0.58, 3.03, 0.09), 0.016, STEEL, 10, 0.6)
		part.lathe([(0, 0.018), (0.02, 0.027), (0.09, 0.024), (0.11, 0)], 12,
		           aim((s * 0.58, 3.03, 0.08), (0, 0.15, 1)), DARK, 1.8)
	# The dash's face leans back towards the eye, under a brow that shades it.
	part.prism([(-0.71, 3.46, -0.25), (-0.71, 3.40, -0.02), (-0.71, 3.60, 0.15), (-0.71, 3.86, 0.15), (-0.71, 3.86, -0.25)],
	           (1.42, 0, 0), DARK, 1.7)
	part.prism([(-0.64, 3.555, 0.150), (-0.64, 3.53, 0.185), (-0.60, 3.60, 0.205), (-0.60, 3.84, 0.19), (-0.64, 3.84, 0.145)],
	           (1.28, 0, 0), DARK, 1.2)
	face = aim((0, 3.50, 0.065), (0, -0.17, 0.2))
	row = -SCREEN_DROP - SCREEN_HEIGHT / 2 - BUTTONS_BELOW
	for place, x in SCREENS.items():
		part.box((x, -SCREEN_DROP - (FRAME_FOOT - FRAME_MARGIN) / 2, 0.004),
		         (SCREEN_WIDTH + 2 * FRAME_MARGIN, SCREEN_HEIGHT + FRAME_MARGIN + FRAME_FOOT, 0.022), STEEL, 0.42, 0.007, face)
		part.box((x, -SCREEN_DROP, FRAME_FRONT - 0.006),
		         (SCREEN_WIDTH + 2 * INSET_MARGIN, SCREEN_HEIGHT + 2 * INSET_MARGIN, 0.012), DARK, 0.5, 0.003, face)
		part.box((x, row, FRAME_FRONT - 0.006), (SCREEN_WIDTH + 2 * INSET_MARGIN, BUTTON_CAP[1] + 0.004, 0.012),
		         DARK, 0.35, 0.002, face)
		for k, page in enumerate(PAGES):
			across = ((k + 0.5) / len(PAGES) - 0.5) * SCREEN_WIDTH
			ship.buttons.append((place, page, face @ Vector((x + across, row, FRAME_FRONT)),
			                     face.to_3x3() @ Vector((0, 0, 1))))
	for place, x in SCREENS.items():
		ship.screen(place, [face @ Vector((x + sx * SCREEN_WIDTH / 2, -SCREEN_DROP + sy * SCREEN_HEIGHT / 2, 0.019))
		                    for sx, sy in ((-1, 1), (1, 1), (1, -1), (-1, -1))])
	# The switch is in the gap between the left and the centre screens.
	ship.lamp_switch(part, face, -SIDE_X / 2, 0)
	# The landing gear's lever is in the other gap.
	ship.gear_lever(part, face, SIDE_X / 2, 0)
	# Its lamps: one each side of the pilot's head under the canopy's bar, for the dash and the consoles, short of the pad
	# under the ship; and dim strips under the brow, along the dash's foot and up the windscreen's posts. All are on the
	# side the eye is, so that none is mirrored in the glass ahead or in the screens.
	for x in (-0.22, 0.22):
		lamp, way = Vector((x, t[1].y, t[1].z - 0.032)), Vector((0, 0.25, -0.97)).normalized()
		part.bar(lamp + Vector((-0.1, 0, 0.004)), lamp + Vector((0.1, 0, 0.004)), 0.045, 0.02, STEEL, way, 0.5, 0.004)
		ship.lamp(lamp + way * 0.011, way, (0.17, 0, 0), 0.028, LAMP_GLOW, 1.7)
	ship.lamp((0, 3.541, 0.166), (0, -0.8, -0.6), (1.24, 0, 0), 0.007, STRIP_GLOW, 0)
	ship.lamp((0, 3.40, -0.028), (0, -1, 0), (1.38, 0, 0), 0.007, STRIP_GLOW, 0)
	# What the screens light about them, from before them, where the eye finds no gleam of it in the glass.
	ship.lamp((0, 3.05, 0.05), (0, 1, -0.1), (0.8, 0, 0), 0, 0, 0.9, always=True)
	eye = Vector(STARTER_EYE)
	for p, q in ((a[0], t[0]), (a[1], t[0])):
		for side in (Vector, port_side):
			foot_at, head_at = side(p).lerp(side(q), 0.06), side(p).lerp(side(q), 0.94)
			along = (head_at - foot_at).normalized()
			near = eye - (foot_at + head_at) / 2
			near = (near - along * near.dot(along)).normalized()
			ship.lamp((foot_at + head_at) / 2 + near * 0.030, near, head_at - foot_at, 0.005, STRIP_GLOW, 0)
	ship.add(part)

	# The nose: a dark cap over the sensors, a lamp cluster in each cheek of it and a docking probe's cover.
	part = ship.part()

	def cap_corners(y):
		w, top, bottom = curve([(4.56, 0.76, 0.025, -0.46), (4.64, 0.755, 0.02, -0.455), (4.80, 0.66, -0.06, -0.385),
		                        (4.885, 0.52, -0.13, -0.31)], y)
		return octagon(w, top, bottom, (0.14, 0.12), (0.2, 0.18), 0.04)

	cap = Loft(part, [4.885, 4.84, 4.80, 4.72, 4.64, 4.56], cap_corners, mat=DARK)
	part.paint([f for row in cap.grid for f in row] + cap.caps, DARK, 0.95)
	part.box((0, 4.87, -0.215), (0.56, 0.05, 0.09), STEEL, 0.5, 0.012)
	part.box((0, 4.885, -0.215), (0.50, 0.03, 0.055), GLASS, 1.0, 0.006)
	for s in (-1, 1):
		for k in range(3):
			lamp = aim((s * (0.36 + 0.095 * k), 4.868 - 0.042 * k, -0.215), (s * 0.12 * k, 1, 0))
			part.lathe([(-0.06, 0.036), (0.02, 0.036), (0.02, 0.029), (-0.01, 0.012), (-0.01, 0)], 18, lamp, STEEL, 0.95)
			part.lathe([(0.006, 0.028), (0.014, 0.028), (0.018, 0)], 18, lamp, GLASS, 1.0)
	ship.add(part)
	# On the deck ahead of the windscreen: a hatch, its latches, and a vent for the glass.
	slope = math.atan2(0.29 - 0.155, 3.9 - 4.35)
	deck = Matrix.Translation((0, 4.22, 0.196)) @ Matrix.Rotation(slope, 4, 'X')
	part = ship.part()
	part.box((0, 0, 0.004), (0.46, 0.34, 0.02), PALE, 0.78, 0.008, deck)
	for s in (-1, 1):
		part.box((s * 0.15, -0.12, 0.016), (0.05, 0.03, 0.02), STEEL, 0.7, 0.004, deck)
		part.box((s * 0.15, 0.18, 0.006), (0.08, 0.04, 0.028), STEEL, 0.7, 0.006, deck)
		part.box((s * 0.39, -0.02, 0.004), (0.14, 0.26, 0.014), DARK, 1.0, 0.004, deck)
		for k in range(5):
			part.box((s * 0.39, -0.12 + 0.05 * k, 0.012), (0.12, 0.02, 0.012), STEEL, 0.6, 0.003, deck)
	ship.add(part)
	return ship


def make_trader():
	# 28 x 56 x 14 m: a crewed head, a spine with a propellant tank above and below, and four cargo holds.
	ship = Ship('trader-long-haul-a', 'hull-trader-long-haul', [PALE, OCHRE, STEEL, GLASS, LIT], side=13.8)
	gap, lift = 0.028, 0.035
	slate, brick, dark = (0.26, 0.33, 0.40), (0.47, 0.265, 0.185), (0.12, 0.125, 0.14)

	def plain(flat, y, rng):
		return PALE, plate_tint(rng, 0.6 if flat == 3 else PLATE)

	# The head.
	head = [(13.4, 5.0, 2.2, -3.2), (15.0, 6.2, 3.0, -4.0), (21.5, 6.2, 3.0, -4.0), (24.6, 5.3, 1.7, -3.5),
	        (26.4, 4.3, 0.3, -2.9)]

	def head_corners(y):
		w, top, bottom = curve(head, y)
		return octagon(w, top, bottom, (1.3, 1.2), (1.5, 1.5), 0.3)

	part = ship.part()
	Loft(part, spread(26.4, 13.4, 1.0), head_corners).plate((2, 4), gap, lift, 'trader-head', plain)
	nose = Loft(part, [27.9, 27.5, 26.9, 26.2], lambda y: octagon(
	    *curve([(26.2, 4.2, 0.2, -2.8), (26.9, 4.1, 0.05, -2.75), (27.9, 3.0, -0.75, -2.1)], y),
	    (0.9, 0.8), (1.0, 1.0), 0.25))
	part.paint([f for row in nose.grid for f in row] + nose.caps, PALE, dark)
	part.box((0, 27.86, -1.42), (3.4, 0.2, 0.5), STEEL, 0.5, 0.06)
	part.box((0, 27.95, -1.42), (3.0, 0.1, 0.3), GLASS, 1.0, 0.03)
	ship.add(part)
	part = ship.part()
	# The bridge, over the head, its glass raked all round the front.
	wheelhouse(ship, part, [(-2.2, 22.6), (2.2, 22.6), (3.9, 20.6), (3.9, 17.4), (-3.9, 17.4), (-3.9, 20.6)], 4.1, 5.45, 0.12,
	           [True, True, True, False, True, True], 0.14, 1.45, 0.45, TRADER_EYE, gear=True)
	plinth = [(15.3, 4.5, 3.8), (20.8, 4.5, 3.8), (22.6, 3.3, 3.8), (23.5, 2.8, 2.2)]

	def plinth_corners(y):
		w, top = curve(plinth, y)
		return octagon(w, top, 1.0, (0.5, 0.45), (0.3, 0.3), 0.15)

	buried = (2, 3, 4)
	body = Loft(part, [23.5, 23.05] + spread(22.6, 20.8, 0.9) + spread(20.8, 15.3, 0.92)[1:], plinth_corners)
	body.plate((2, 3), gap, lift, 'trader-plinth', plain, 0.5, skip=buried)
	part.plates([([body.caps[1]], PALE, PLATE)], gap, lift)
	ship.add(part)
	# The deckhouse behind it lies across the ship: a loft turned about.
	part = ship.part()

	def house_corners(y):
		half, top = curve([(-3.5, 0.9, 5.15), (-3.3, 1.05, 5.3), (3.3, 1.05, 5.3), (3.5, 0.9, 5.15)], y)
		return octagon(half, top, 3.5, (0.22, 0.22), (0.1, 0.1), 0.08)

	body = Loft(part, [3.5] + spread(3.3, -3.3, 0.66) + [-3.5], house_corners)
	body.plate((2, 4), gap, lift, 'trader-house', plain, 0.5, skip=buried)
	for cap in body.caps:
		part.plates([([cap], PALE, PLATE)], gap, lift)
	part.bm.transform(Matrix.Translation((0, 16.55, 0)) @ Matrix.Rotation(math.pi / 2, 4, 'Z'))
	ship.add(part)
	part = ship.part()
	railing(part, [(4.0, 17.2, 3.8), (4.0, 15.6, 3.8), (-4.0, 15.6, 3.8), (-4.0, 17.2, 3.8)], step=1.4)
	dish(part, (-2.1, 16.5, 5.9), (-0.3, 0.6, 0.6), 0.75)
	part.cylinder((-2.1, 16.5, 5.2), (-2.1, 16.5, 5.9), 0.09, STEEL, 8)
	part.cylinder((2.0, 16.4, 5.2), (2.0, 16.4, 7.0), 0.06, STEEL, 8)
	part.cylinder((1.5, 16.4, 6.4), (2.5, 16.4, 6.4), 0.035, STEEL, 6)
	part.box((0.2, 16.5, 5.45), (1.4, 1.1, 0.5), PALE, 0.78, 0.08)
	ship.add(part)
	part = ship.part()
	window_row(part, (6.24, 21.2, 0.35), (6.24, 17.2, 0.35), 4, (0.42, 0.55), (1, 0, 0))
	airlock(part, (6.24, 15.75, -0.55), (1, 0, 0))
	rungs(part, (6.2, 15.75, -3.2), (6.2, 15.75, -1.95), (0, 1, 0), 0.5, 5, 0.025, (0.16, 0, 0))
	jet_block(ship, part, (6.5, 23.0, -0.9), (1.5, 2.1, 1.5), 0.30, ((1, 0, 0), (0, 0, 1), (0, 0, -1), (0, 1, 0)))
	foot(ship, 'front', (3.4, 20.0, -7.0), -3.9, -4.04, 1.5, 0.32)
	part.box((0, 0, 0.06), (1.0, 1.1, 0.2), PALE, 0.74, 0.03,
	         Matrix.Translation((1.6, 24.2, 1.87)) @ Matrix.Rotation(math.atan2(-1.3, 3.1), 4, 'X'))
	for k in range(3):
		lamp = aim((3.1 + 0.42 * k, 27.45 - 0.32 * k, -1.42), (0.15 * k, 1, 0))
		part.lathe([(-0.4, 0.17), (0.08, 0.17), (0.08, 0.14), (-0.05, 0.06), (-0.05, 0)], 14, lamp, STEEL, 0.95)
		part.lathe([(0.02, 0.135), (0.05, 0.135), (0.07, 0)], 14, lamp, LIT, 1.0)
	ship.add(part, mirror=True)

	# The spine and the tanks along it.
	part = ship.part()

	def spine_corners(y):
		return octagon(2.3, 1.9, -1.9, (0.6, 0.6), (0.6, 0.6), 0.12)

	Loft(part, spread(14.5, -15.0, 1.5), spine_corners).plate((1, 3), gap, lift, 'trader-spine', lambda flat, y, rng: (
	    STEEL, plate_tint(rng, 0.5)), 0.5)
	for z, r in ((3.3, 1.45), (-3.3, 1.3)):
		tank(part, (0, 12.6, z), (0, 0.2, z), r, PALE, 0.95, 28, 5)
		tank(part, (0, -0.4, z), (0, -13.4, z), r, PALE, 0.92, 28, 5)
		part.tube([(0, 13.6, z), (0, -14.5, z)], 0.28, STEEL, 10)
	ship.add(part)
	part = ship.part()
	part.tube([(1.75, 14.0, 2.2), (1.75, -14.8, 2.2)], 0.16, STEEL, 8, 0.75)
	part.tube([(2.1, 14.0, 1.75), (2.1, -14.8, 1.75)], 0.11, OCHRE, 8, 0.75)
	for y in spread(13.0, -13.6, 2.66):
		part.box((1.2, y, 2.05), (2.0, 0.22, 0.5), STEEL, 0.5, 0.03)
	ship.add(part, mirror=True)

	# The holds: a ribbed shell on two clamps, a loading door in its flank and hatches above.
	for k, (fore, aft, tint) in enumerate(((12.9, 0.35, slate), (-0.65, -13.2, brick))):
		part = ship.part()
		mid = (fore + aft) / 2

		def hold_corners(y):
			end = min(fore - y, y - aft)
			s = min(1.0, 0.93 + 0.07 * end / 0.9)
			return [(8.6 + x * s, -0.35 + z * s, r) for x, z, r in octagon(5.15, 5.55, -5.55, (1.5, 1.5), (1.5, 1.5), 0.35)]

		def hold_look(flat, y, rng, tint=tint):
			c = plate_tint(rng, 1.0, 0.07, 0.12)
			return PALE, tuple(a * b for a, b in zip(tint, c))

		stations = [fore, fore - 0.45, fore - 0.9] + spread(fore - 2.1, aft + 2.1, 1.2) + [aft + 0.9, aft + 0.45, aft]
		hold = Loft(part, stations, hold_corners)
		hold.plate((2, 4), gap, lift, f'trader-hold-{k}', hold_look, 0.25)
		part.paint(hold.caps, PALE, tuple(c * 0.75 for c in tint))
		for y in (fore - 1.5, mid + 2.2, mid - 2.2, aft + 1.5):
			ring = [(8.6 + x, -0.35 + z, r) for x, z, r in octagon(5.28, 5.68, -5.68, (1.55, 1.55), (1.55, 1.55), 0.35)]
			band = Loft(part, [y + 0.16, y - 0.16], lambda _, ring=ring: ring, cell=20.0)
			part.paint([f for row in band.grid for f in row] + band.caps, STEEL, 0.62)
		# The loading door, of slats, with its stripes and its step.
		part.box((13.76, mid, -0.9), (0.14, 3.7, 4.5), STEEL, 0.5, 0.04)
		for j in range(9):
			part.box((13.83, mid, -2.83 + 0.48 * j), (0.12, 3.3, 0.42), PALE, tuple(c * 1.25 for c in tint), 0.03)
		for j in range(8):
			y = mid - 1.65 + 0.44 * j
			part.prism([(13.82, y, 1.22), (13.82, y + 0.22, 1.22), (13.82, y + 0.34, 1.36), (13.82, y + 0.12, 1.36)],
			           (0.03, 0, 0), OCHRE, 0.95)
		rungs(part, (13.7, mid + 2.95, -3.4), (13.7, mid + 2.95, 3.4), (0, 1, 0), 0.45, 18, 0.022, (0.16, 0, 0))
		for y in (fore - 3.0, aft + 3.0):
			part.box((8.6, y, 5.24), (2.6, 1.9, 0.18), PALE, tuple(c * 1.1 for c in tint), 0.05)
			part.box((8.6, y, 5.33), (1.9, 1.2, 0.14), PALE, tuple(c * 1.2 for c in tint), 0.04)
			for dx in (-1.2, 1.2):
				part.box((8.6 + dx, y, 5.36), (0.16, 0.5, 0.12), STEEL, 0.7, 0.02)
		railing(part, [(11.7, fore - 1.3, 5.2), (11.7, aft + 1.3, 5.2)], 1.05, 1.6, 0.03)
		# The hold's own number of bars, on its forward end: a frame a docking arm takes.
		part.box((8.6, fore + 0.02, -0.35), (3.2, 0.24, 3.2), STEEL, 0.5, 0.06)
		part.box((8.6, fore + 0.10, -0.35), (2.5, 0.2, 2.5), PALE, dark, 0.05)
		part.torus(0.8, 0.12, aim((8.6, fore + 0.22, -0.35), (0, 1, 0)), STEEL, 24, 6, 0.8)
		# Stiffeners over both end walls, and a frame about each.
		for end, way in ((fore, 1), (aft, -1)):
			for x in (-3.9, -2.6, 2.6, 3.9):
				tall = 9.2 if abs(x) < 3 else 8.4
				part.box((8.6 + x, end + way * 0.06, -0.35), (0.28, 0.3, tall), PALE, tuple(c * 0.95 for c in tint), 0.05)
			for z in (-3.6, 2.9):
				part.box((8.6, end + way * 0.05, z), (8.6, 0.26, 0.26), PALE, tuple(c * 0.9 for c in tint), 0.05)
			window_row(part, (6.9, end + way * 0.02, 3.75), (10.3, end + way * 0.02, 3.75), 2, (0.4, 0.3), (0, way, 0))
		for y in (fore - 2.6, aft + 2.6):
			part.box((2.95, y, 0.0), (1.7, 1.0, 1.9), STEEL, 0.55, 0.12)
			part.cylinder((2.2, y, -1.5), (3.8, y, -2.7), 0.16, STEEL, 8, 0.7)
			part.cylinder((2.2, y, 1.5), (3.8, y, 2.7), 0.16, STEEL, 8, 0.7)
		foot(ship, f'hold-{k + 1}', (9.2, mid, -7.0), -5.7, -5.94, 1.7, 0.4)
		ship.add(part, mirror=True)

	# The engines: a block with a tank's domes in its face, radiators outboard and two bells.
	block = [(-22.4, 7.0, 3.6, -3.6), (-21.0, 8.0, 4.5, -4.5), (-16.4, 8.0, 4.5, -4.5), (-14.2, 6.8, 3.6, -3.6)]

	def block_corners(y):
		w, top, bottom = curve(block, y)
		return octagon(w, top, bottom, (1.7, 1.5), (1.7, 1.5), 0.35)

	def block_look(flat, y, rng):
		if y < -21.0:
			return STEEL, plate_tint(rng, 0.58)
		if y > -16.4:
			return OCHRE, plate_tint(rng)
		return PALE, plate_tint(rng, 0.62 if flat == 3 else PLATE)

	part = ship.part()
	body = Loft(part, spread(-14.2, -22.4, 0.82), block_corners)
	body.plate((2, 4), gap, lift, 'trader-block', block_look, 0.3, breaks=(-16.4, -21.0))
	part.paint(body.caps, STEEL, 0.5)
	for x in (-2.4, 2.4):
		vent(part, (x, -18.8, 4.53), (3.0, 3.4, 0.16), Matrix(), 12)
	vent(part, (0, -18.8, -4.53), (5.0, 3.4, 0.16), Matrix.Rotation(math.pi, 4, 'X'), 12)
	rng = random.Random('trader-stern')
	greebles(part, rng, (1.2, -22.3, -2.4), (-2.4, 0, 0), (0, 0, 4.8), 22, 0.25, 0.9, 0.5, [STEEL, PALE])
	greebles(part, rng, (6.0, -22.3, 2.4), (-12.0, 0, 0), (0, 0, 0.9), 22, 0.25, 0.8, 0.4, [STEEL, PALE, STEEL])
	greebles(part, rng, (6.0, -22.3, -3.3), (-12.0, 0, 0), (0, 0, 0.9), 22, 0.25, 0.8, 0.4, [STEEL, PALE, STEEL])
	part.lathe([(0, 0.5)] + [(0.1 + 0.4 * math.sin(a), 0.5 * math.cos(a)) for a in (0, 0.4, 0.8, 1.2)] + [(0.5, 0)], 18,
	           Matrix.Translation((0, -16.2, 4.4)), PALE, 0.95)
	ship.add(part)
	part = ship.part()
	engine_mount(ship, part, (3.95, -28.0, 0), 2.75, 4.7, -22.4, True)
	# Radiators, raked up and down from a boom.
	part.box((10.4, -18.6, 0), (5.4, 1.3, 0.9), STEEL, 0.55, 0.12)
	for s in (-1, 1):
		radiator(part, (8.0, -18.6 + s * 0.04, s * 0.35), 4.2, 7.0, s * 0.50, 0.59, 0.12)
	jet_block(ship, part, (12.71, -18.6, 0), (1.5, 2.0, 1.5), 0.30, ((1, 0, 0), (0, 0, 1), (0, 0, -1)))
	foot(ship, 'rear', (5.2, -18.6, -7.0), -4.4, -4.54, 1.7, 0.38)
	ship.add(part, mirror=True)
	ship.gear_seconds = 4
	return ship


def make_freighter():
	# 40 x 120 x 25 m: a crewed head with a bridge above the load, twelve stacks of containers, three engines.
	ship = Ship('freighter-medium-a', 'hull-freighter-medium', [PALE, OCHRE, STEEL, GLASS, LIT], side=19.4)
	gap, lift = 0.05, 0.06
	dark = (0.12, 0.125, 0.14)
	colours = [(0.26, 0.33, 0.40), (0.47, 0.265, 0.185), (0.30, 0.34, 0.29), (0.66, 0.65, 0.62), (0.20, 0.24, 0.30),
	           (0.50, 0.33, 0.15), (0.40, 0.23, 0.17), (0.30, 0.34, 0.38), (0.22, 0.27, 0.33)]

	def plain(flat, y, rng):
		return PALE, plate_tint(rng, 0.6 if flat == 3 else PLATE)

	# The head, its dark nose and the decks stepped up to the bridge.
	head = [(43.0, 8.0, 3.6, -7.6), (45.0, 9.4, 4.6, -8.8), (53.0, 9.4, 4.6, -8.8), (56.0, 8.0, 2.6, -7.6),
	        (57.6, 6.8, 0.9, -6.6)]

	def head_corners(y):
		w, top, bottom = curve(head, y)
		return octagon(w, top, bottom, (2.2, 2.0), (3.0, 3.0), 0.5)

	part = ship.part()
	Loft(part, spread(57.6, 43.0, 1.25), head_corners).plate((2, 4), gap, lift, 'freighter-head', plain, 0.6)
	nose = Loft(part, [59.88, 59.2, 58.2, 57.3], lambda y: octagon(
	    *curve([(57.3, 6.7, 0.8, -6.5), (58.2, 6.5, 0.5, -6.3), (59.88, 4.7, -1.1, -4.9)], y),
	    (1.6, 1.5), (2.0, 2.0), 0.4))
	part.paint([f for row in nose.grid for f in row] + nose.caps, PALE, dark)
	part.box((0, 59.8, -3.0), (5.2, 0.3, 0.9), STEEL, 0.5, 0.08)
	part.box((0, 59.9, -3.0), (4.6, 0.2, 0.55), GLASS, 1.0, 0.04)
	ship.add(part)
	part = ship.part()
	for w, fore, aft, low, high in ((7.6, 54.2, 43.8, 4.2, 6.9), (6.4, 52.8, 44.0, 6.8, 9.2)):
		tier(part, w, fore, aft, low, high)
	railing(part, [(7.45, 44.0, 6.95), (7.45, 51.4, 6.95), (5.0, 54.0, 6.95), (-5.0, 54.0, 6.95), (-7.45, 51.4, 6.95),
	               (-7.45, 44.0, 6.95)], r=0.04)
	wheelhouse(ship, part, [(-3.0, 51.6), (3.0, 51.6), (5.2, 49.6), (5.2, 46.2), (-5.2, 46.2), (-5.2, 49.6)], 9.7, 11.1, 0.07,
	           [True, True, True, False, True, True], 0.16, 1.5, 0.45, FREIGHTER_EYE, gear=True)
	# The bridge's wings, out over the load's edge, to see astern by.
	part.box((0, 47.6, 9.45), (25.0, 2.6, 0.35), PALE, 0.8, 0.06)
	for s in (-1, 1):
		railing(part, [(s * 5.4, 48.8, 9.6), (s * 12.4, 48.8, 9.6), (s * 12.4, 46.4, 9.6), (s * 5.4, 46.4, 9.6)], r=0.04)
		part.box((s * 11.6, 47.6, 10.1), (0.7, 0.9, 1.0), STEEL, 0.6, 0.06)
		for x in (7.8, 11.4):
			part.bar((s * x, 47.6, 9.4), (s * (x - 3.6), 47.6, 6.9), 0.2, 0.3, STEEL, (0, 1, 0), 0.6, 0.03)
		window_row(part, (s * 7.62, 50.6, 5.6), (s * 7.62, 45.2, 5.6), 5, (0.6, 0.75), (s, 0, 0))
		window_row(part, (s * 6.42, 49.6, 8.05), (s * 6.42, 45.2, 8.05), 4, (0.6, 0.75), (s, 0, 0))
		window_row(part, (s * 9.46, 52.6, 0.9), (s * 9.46, 47.6, 0.9), 5, (0.55, 0.7), (s, 0, 0))
		airlock(part, (s * 9.46, 45.8, -1.4), (s, 0, 0))
	window_row(part, (-4.2, 54.22, 5.6), (4.2, 54.22, 5.6), 6, (0.6, 0.75), (0, 1, 0))
	window_row(part, (-3.3, 52.82, 8.05), (3.3, 52.82, 8.05), 5, (0.6, 0.75), (0, 1, 0))
	part.cylinder((0, 47.0, 11.4), (0, 47.0, 12.5), 0.12, STEEL, 8)
	part.cylinder((-1.3, 47.0, 12.15), (1.3, 47.0, 12.15), 0.07, STEEL, 6)
	part.box((-1.0, 47.0, 12.3), (1.5, 0.3, 0.22), PALE, 0.95, 0.04)
	part.cylinder((-2.9, 47.4, 11.4), (-2.9, 47.4, 11.75), 0.12, STEEL, 8)
	part.lathe([(0, 0.5)] + [(0.1 + 0.4 * math.sin(a), 0.5 * math.cos(a)) for a in (0, 0.4, 0.8, 1.2)] + [(0.5, 0)], 16,
	           Matrix.Translation((2.8, 47.4, 11.5)), PALE, 0.95)
	ship.add(part)
	part = ship.part()
	jet_block(ship, part, (9.7, 55.2, -2.6), (2.2, 3.2, 2.2), 0.46, ((1, 0, 0), (0, 0, 1), (0, 0, -1), (0, 1, 0)))
	foot(ship, 'front', (5.4, 49.5, -12.5), -8.7, -8.86, 2.6, 0.55)
	for k in range(3):
		lamp = aim((4.3 + 0.62 * k, 59.35 - 0.62 * k, -3.0), (0.2 * k, 1, 0))
		part.lathe([(-0.6, 0.26), (0.12, 0.26), (0.12, 0.21), (-0.05, 0.1), (-0.05, 0)], 14, lamp, STEEL, 0.95)
		part.lathe([(0.04, 0.2), (0.08, 0.2), (0.1, 0)], 14, lamp, LIT, 1.0)
	part.box((0, 0, 0.1), (1.6, 1.6, 0.4), PALE, 0.74, 0.06,
	         Matrix.Translation((3.0, 55.1, 3.2)) @ Matrix.Rotation(math.atan2(-2.0, 3.0), 4, 'X'))
	ship.add(part, mirror=True)

	# The spine: a lattice with a pressurised way along it, open above.
	fore, pitch, bays, long = 42.2, 13.35, 6, 12.19
	aft = fore - pitch * bays
	part = ship.part()
	part.cylinder((0, 44.0, 1.2), (0, aft - 8.2, 1.2), 1.7, PALE, 20, 0.84)
	for k in range(bays * 2 + 1):
		part.torus(1.72, 0.13, aim((0, fore - 0.4 - pitch / 2 * k, 1.2), (0, 1, 0)), STEEL, 20, 4, 0.6)
	tank(part, (0, 41.5, -4.2), (0, 3.0, -4.2), 2.3, PALE, 0.9, 20, 5)
	tank(part, (0, 1.5, -4.2), (0, -37.0, -4.2), 2.3, PALE, 0.9, 20, 5)
	ship.add(part)
	part = ship.part()
	for z in (-7.0, 5.2):
		part.bar((3.6, 44.0, z), (3.6, aft - 8.2, z), 0.6, 0.6, STEEL, tint=0.6, bevel=0.06)
	for k in range(bays * 2):
		a, b = fore + 0.6 - pitch / 2 * k, fore + 0.6 - pitch / 2 * (k + 1)
		if k % 2:
			a, b = b, a
		r = 0.2 if k % 2 else 0.19  # no two that meet share a rim
		part.cylinder((3.6, a, -7.0), (3.6, b, 5.2), r, STEEL, 6, 0.6)
		part.cylinder((3.6, a, 5.2), (0.0, b, 5.35), r * 0.7, STEEL, 6, 0.6)
	for k in range(bays * 2 + 1):
		part.bar((3.6, fore + 0.6 - pitch / 2 * k, -7.0), (3.6, fore + 0.6 - pitch / 2 * k, 5.2), 0.35, 0.35, STEEL, (0, 1, 0), 0.6, 0.04)
	part.tube([(2.6, 43.0, 4.4), (2.6, aft - 5, 4.4)], 0.22, OCHRE, 8, 0.8)
	part.tube([(3.0, 43.0, 3.6), (3.0, aft - 5, 3.6)], 0.16, STEEL, 8, 0.8)
	window_row(part, (1.72, fore - 3, 1.5), (1.72, aft + 3, 1.5), 18, (0.4, 0.5), (1, 0, 0), frame=False)
	ship.add(part, mirror=True)

	# The racks: a portal at each end of every bay, beams under the load and a walkway along its foot.
	part = ship.part()
	for k in range(bays + 1):
		y = fore + 0.58 - pitch * k
		for x in (4.3, 11.9, 19.1):
			part.bar((x, y, -10.1), (x, y, 8.7 if x < 19 else 7.4), 0.45, 0.55, STEEL, (0, 1, 0), 0.62, 0.05)
		for z in (-9.9, -1.6, 6.8):
			part.bar((3.4, y, z), (19.3, y, z), 0.5, 0.5, STEEL, tint=0.62, bevel=0.05)
		for a, b in (((4.5, -9.6), (11.7, -1.9)), ((11.7, -9.6), (4.5, -1.9)), ((12.1, -1.3), (18.9, 6.5)), ((18.9, -1.3), (12.1, 6.5))):
			part.cylinder((a[0], y, a[1]), (b[0], y, b[1]), 0.09, STEEL, 4, 0.8)
	for x in (4.4, 11.9, 18.9):
		part.bar((x, fore + 0.9, -9.95), (x, aft + 0.3, -9.95), 0.7, 0.8, STEEL, tint=0.5, bevel=0.06)
	part.box((19.45, (fore + aft) / 2, -9.70), (0.95, fore - aft, 0.12), STEEL, 0.6, 0)
	railing(part, [(19.85, fore, -9.6), (19.85, aft + 0.6, -9.6)], step=2.2, r=0.045)
	for k in (1, 3, 5):
		foot(ship, f'rack-{k // 2 + 1}', (11.9, fore + 0.58 - pitch * k, -12.5), -10.2, -10.35, 2.6, 0.6)
	ship.add(part, mirror=True)

	# The load. Some slots are empty, more of them towards the top, as a working ship's are.
	rng = random.Random('freighter-load')
	wide, tall, across, tiers = 2.46, 2.6, 6, 7
	for side in (-1, 1):
		part = ship.part()
		for bay in range(bays):
			y = fore - pitch * bay - long / 2
			heights = [tiers if rng.random() < 0.6 else tiers - rng.choice((1, 1, 2, 3)) for _ in range(across)]
			for column in range(across):
				for level in range(heights[column]):
					outer = column == across - 1
					beside = min(heights[max(0, column - 1)], heights[min(across - 1, column + 1)])
					top = level == heights[column] - 1
					if not (outer or top or column == 0 or level == 0 or level >= beside):
						continue
					at = (side * (4.72 + wide * (column + 0.5)), y, -9.35 + tall * (level + 0.5))
					c = plate_tint(rng, 1.0, 0.10, 0.1)
					tint = tuple(a * b for a, b in zip(rng.choice(colours), c))
					bare = outer or level >= heights[min(across - 1, column + 1)]
					crate(part, at, (2.42, long, 2.56), PALE, tint, side if bare else 0, top)
		ship.add(part)

	# Four spheres of propellant, between the load and the engines.
	part = ship.part()
	for x, z in ((8.2, -4.4), (8.2, 4.4)):
		rings = [(-3.9 * math.cos(a), 3.9 * math.sin(a)) for a in (math.pi * k / 12 for k in range(1, 12))]
		part.lathe([(-3.9, 0)] + rings + [(3.9, 0)], 28, aim((x, aft - 3.4, z), (0, 0, 1)), PALE, 0.95)
		part.torus(3.95, 0.16, Matrix.Translation((x, aft - 3.4, z)), STEEL, 28, 6, 0.6)
		for k in range(4):
			a = math.pi / 4 + math.pi / 2 * k
			part.cylinder((x + 3.9 * math.cos(a), aft - 3.4 + 3.9 * math.sin(a), z),
			              (x + 3.2 * math.cos(a), aft - 3.4 + 3.2 * math.sin(a), z - (4.4 if z > 0 else 4.6)), 0.14, STEEL, 6, 0.7)
	# Their cradle hangs from the spine's rail and is stayed to the engine block.
	part.bar((3.4, aft - 3.4, -9.0), (14.0, aft - 3.4, -9.0), 3.0, 0.5, STEEL, tint=0.55, bevel=0.05)
	for y in (aft - 4.5, aft - 2.3):
		part.bar((3.65, y, -6.9), (3.65, y, -8.9), 0.45, 0.5, STEEL, (0, 1, 0), 0.6, 0.05)
	for x in (5.0, 11.4):
		part.bar((x, aft - 4.4, -9.0), (x, aft - 9.4, -7.4), 0.5, 0.5, STEEL, (1, 0, 0), 0.6, 0.05)
	ship.add(part, mirror=True)

	# The engine block.
	front, back = aft - 7.6, -51.0
	block = [(back, 14.0, 6.2, -6.8), (back + 2.0, 15.4, 7.6, -8.2), (front - 2.0, 15.4, 7.6, -8.2), (front, 13.8, 6.2, -6.8)]

	def block_corners(y):
		w, top, bottom = curve(block, y)
		return octagon(w, top, bottom, (2.8, 2.4), (2.8, 2.4), 0.5)

	def block_look(flat, y, rng):
		if y < back + 2.0:
			return STEEL, plate_tint(rng, 0.58)
		if y > front - 1.4:
			return OCHRE, plate_tint(rng)
		return PALE, plate_tint(rng, 0.62 if flat == 3 else PLATE)

	part = ship.part()
	body = Loft(part, spread(front, back, 0.7), block_corners, cell=2.0)
	body.plate((2, 4), gap, lift, 'freighter-block', block_look, 0.6, breaks=(front - 1.4, back + 2.0))
	part.paint(body.caps, STEEL, 0.5)
	rng = random.Random('freighter-stern')
	for z in (4.95, -5.55):
		cabinets(part, rng, (-10.8, back, z), (10.8, back, z), (0, 0, 1), 18, 1.15)
	for x in (-4.8, 4.8):
		cabinets(part, rng, (x, back, -4.3), (x, back, 3.7), (1, 0, 0), 7, 1.3)
	mid = (front + back) / 2
	for x in (-8.0, 0.0, 8.0):
		vent(part, (x, mid, 7.66), (4.4, 2.6, 0.3), Matrix(), 9)
	for s in (-1, 1):
		railing(part, [(s * 12.2, front - 2.2, 7.6), (s * 12.2, back + 2.2, 7.6)], r=0.04)
	engine_mount(ship, part, (0, -60.0, -0.3), 3.9, 7.6, back, False)
	ship.add(part)
	part = ship.part()
	engine_mount(ship, part, (9.6, -60.0, -0.3), 3.9, 7.6, back, True)
	part.box((16.0, mid, -0.3), (2.6, 2.4, 1.8), STEEL, 0.55, 0.2)
	for s in (-1, 1):
		radiator(part, (15.2, mid + s * 0.05, -0.3 + s * 1.2), 3.2, 6.4, s * 0.95, 0.62, 0.14)
	jet_block(ship, part, (18.072, mid, -0.3), (2.2, 2.8, 2.2), 0.46, ((1, 0, 0), (0, 0, 1), (0, 0, -1)))
	foot(ship, 'rear', (8.0, mid, -12.5), -8.0, -8.26, 2.8, 0.6)
	ship.gear_seconds = 6
	rungs(part, (15.4, mid - 1.9, -5.2), (15.4, mid - 1.9, 4.8), (0, 1, 0), 0.5, 24, 0.03, (0.2, 0, 0))
	ship.add(part, mirror=True)
	return ship


def make_carrier():
	# 76 x 280 x 56 m: a bulk carrier on a nuclear pulse drive. From the stern: the pusher plate, its two stages of
	# shock absorbers, the thrust frame, a shadow shield, the pulse units' magazine, ten holds and the crew.
	ship = Ship('pulse-carrier-a', 'hull-pulse-carrier', [PALE, OCHRE, STEEL, GLASS, LIT], side=30.9)
	gap, lift = 0.09, 0.11
	dark, slate, brick = (0.12, 0.125, 0.14), (0.26, 0.33, 0.40), (0.36, 0.20, 0.14)
	astern = (0, -1, 0)

	# The pusher plate: dished towards the blast, ribbed on its back, scorched from the middle out.
	part = ship.part()
	plate = aim((0, -136.0, 0), astern)
	face = [(4.0, 27.2), (3.5, 24.0), (3.0, 19.0), (2.6, 14.0), (2.35, 9.0), (2.2, 5.0), (2.1, 2.2)]
	grid = part.lathe([(-1.6, 0), (-1.6, 6.0), (-0.9, 10.0), (0.4, 25.5), (1.2, 28.0), (3.4, 28.0)] + face
	                  + [(-1.5, 2.0), (-1.5, 0)], 56, plate, NOZZLE)
	burn = [(0.24, 0.23, 0.25), (0.30, 0.28, 0.30), (0.42, 0.38, 0.38), (0.56, 0.48, 0.42), (0.70, 0.60, 0.50), (0.84, 0.76, 0.68)]
	for k, row in enumerate(grid):
		if k >= 6:
			part.paint(row, NOZZLE, burn[max(0, 11 - k)] if k < 12 else (0.15, 0.15, 0.16))
		else:
			part.paint(row, NOZZLE, 0.75)
	for k in range(24):
		a = 2 * math.pi * k / 24
		m = plate @ Matrix.Rotation(a, 4, 'Z')
		part.prism([m @ Vector(p) for p in ((7.0, -0.35, -0.9), (7.0, -0.35, -4.2), (19.0, -0.35, -2.4), (26.6, -0.35, 0.0), (26.6, -0.35, 0.9))],
		           (m.to_3x3() @ Vector((0, 0.7, 0))), STEEL, 0.55)
	for r in (12.5, 22.5):
		part.torus(r, 0.55, plate @ Matrix.Translation((0, 0, -2.6 if r < 20 else -1.2)), STEEL, 40, 4, 0.6)
	# Studs round the face, the size of a person, holding its wearing plates.
	for r, n in ((24.6, 28), (16.5, 18)):
		for k in range(n):
			a = 2 * math.pi * (k + 0.5) / n
			z = curve([(p[1], p[0]) for p in reversed(face)], r)[0]
			part.lathe([(-0.3, 0.5), (0.2, 0.42), (0.2, 0)], 6, plate @ Matrix.Translation((r * math.cos(a), r * math.sin(a), z)),
			           NOZZLE, 0.45)

	# First stage: gas bags between rings. Second stage: eight pistons.
	for k, y in enumerate((-132.4, -129.3, -126.2)):
		part.torus(17.5, 1.75, aim((0, y, 0), astern), PALE, 40, 6, (0.17, 0.165, 0.16))
		part.torus(17.5, 0.5, aim((0, y - 1.55, 0), astern), STEEL, 40, 4, 0.6) if k else None
	part.lathe([(-0.7, 3.2), (-0.7, 21.0), (-0.3, 21.5), (0.9, 21.5), (1.2, 21.0), (1.2, 3.2)] , 56, aim((0, -123.9, 0), astern), STEEL, 0.62)
	for k in range(8):
		a = 2 * math.pi * (k + 0.5) / 8
		x, z = 16.5 * math.cos(a), 16.5 * math.sin(a)
		part.lathe([(0, 2.4), (1.2, 2.4), (1.8, 1.5), (1.8, 0.5)], 12, aim((x, -123.4, z), (0, 1, 0)), STEEL, 0.6)
		part.cylinder((x, -122.5, z), (x, -104.0, z), 1.15, STEEL, 10, 1.0)
		part.lathe([(0, 1.3), (0.2, 2.1), (1.2, 2.1), (1.4, 1.85), (12.2, 1.85), (12.4, 2.2), (13.6, 2.2), (13.6, 0.5)], 10,
		           aim((x, -110.0, z), (0, 1, 0)), PALE, 0.82)
		part.torus(1.9, 0.18, aim((x, -103.0, z), astern), OCHRE, 12, 4, 0.9)
	# The tube the pulse units are fired down, to the middle of the plate.
	part.cylinder((0, -134.6, 0), (0, -96.0, 0), 2.6, STEEL, 16, 0.7)
	for y in spread(-133.0, -99.0, 6.8):
		part.torus(2.7, 0.35, aim((0, y, 0), astern), STEEL, 16, 4, 0.5)
	ship.add(part)
	# The drive's port is the tube's mouth, in the middle of the plate.
	ship.port('engine', (0, -138.1, 0), astern, 2.0, False)

	# The thrust frame.
	frame = [(-98.0, 18.5), (-95.5, 20.5), (-88.0, 20.5), (-82.0, 13.0)]

	def frame_corners(y):
		w, = curve(frame, y)
		return octagon(w, w, -w, (w * 0.5, w * 0.5), (w * 0.5, w * 0.5), 1.2)

	part = ship.part()
	body = Loft(part, spread(-82.0, -98.0, 2.5), frame_corners, cell=7.0)
	body.plate((1, 3), gap, lift, 'carrier-frame', lambda flat, y, rng: (
	    (OCHRE, plate_tint(rng)) if -88.0 > y > -91.5 else (STEEL, plate_tint(rng, 0.6))), 0.7, breaks=(-88.0, -91.5))
	part.paint(body.caps, STEEL, 0.45)
	# The shadow shield keeps the drive's radiation from everything ahead.
	part.lathe([(0, 0), (0, 23.0), (0.8, 24.0), (3.0, 24.0), (3.8, 23.0), (3.8, 0)], 56, aim((0, -80.5, 0), astern), PALE, dark)
	for r in (9.0, 16.0, 21.5):
		part.torus(r, 0.3, aim((0, -80.45, 0), astern), STEEL, 48, 4, 0.5)

	# The magazine: drums of pulse units about the loading tube.
	part.cylinder((0, -81.0, 0), (0, -56.0, 0), 5.0, STEEL, 24, 0.55)
	for k in range(8):
		a = 2 * math.pi * (k + 0.5) / 8
		x, z = 11.0 * math.cos(a), 11.0 * math.sin(a)
		tank(part, (x, -79.5, z), (x, -58.0, z), 3.9, PALE, 0.9 if k % 2 else 0.8, 16, 1)
		for y in (-75.0, -62.0):
			part.cylinder((x * 0.4, y, z * 0.4), (x * 0.8, y, z * 0.8), 0.5, STEEL, 6, 0.6)
	for y in (-76.0, -61.5):
		part.torus(15.4, 0.45, aim((0, y, 0), astern), STEEL, 40, 4, 0.6)
	ship.add(part)

	# The spine, between the holds, with a walk along its top.
	part = ship.part()
	Loft(part, spread(84.0, -58.0, 8.0), lambda y: octagon(5.2, 14.6, -14.0, (1.5, 1.5), (1.5, 1.5), 0.4), cell=8.0).plate(
	    (1, 3), gap, lift, 'carrier-spine', lambda flat, y, rng: (STEEL, plate_tint(rng, 0.55)), 0.5,
	    skip=(1, 2, 4, 5))
	for s in (-1, 1):
		railing(part, [(s * 2.2, 80.0, 14.7), (s * 2.2, -56.0, 14.7)], 1.1, 4.0, 0.06)
		part.tube([(s * 3.2, 82.0, 15.0), (s * 3.2, -57.0, 15.0)], 0.35, OCHRE if s > 0 else STEEL, 8, 0.8)
	ship.add(part)

	# The holds, with folding hatch covers over them and a travelling crane.
	fore, pitch, long = 78.0, 26.6, 25.0
	for k in range(5):
		a, b = fore - pitch * k, fore - pitch * k - long
		mid = (a + b) / 2
		tint = slate if k % 2 == 0 else (0.30, 0.335, 0.36)
		part = ship.part()

		def hold_corners(y):
			s = min(1.0, 0.94 + 0.06 * min(a - y, y - b) / 1.6)
			return [(18.6 + x * s, -1.0 + z * s, r) for x, z, r in octagon(12.4, 15.0, -15.0, (2.5, 2.5), (6.0, 7.0), 0.7)]

		# The flats that face the spine, and the one under the hatch, are not seen: they are left plain.
		hold = Loft(part, [a, a - 1.6] + spread(a - 4.6, b + 4.6, 5.3) + [b + 1.6, b], hold_corners, cell=10.0)
		hold.plate((1, 3), gap, lift, f'carrier-hold-{k}', lambda flat, y, rng, tint=tint: (
		    PALE, tuple(p * q for p, q in zip(tint, plate_tint(rng, 1.0, 0.07)))), 0.4, skip=(4, 5, 6, 7))
		part.paint(hold.caps, PALE, tuple(c * 0.8 for c in tint))
		for end, way in ((a, 1), (b, -1)):
			for x in (-9.0, -4.5, 0.0, 4.5, 9.0):
				part.box((18.6 + x, end + way * 0.1, 1.5), (0.5, 0.6, 21.0), PALE, tuple(c * 0.72 for c in tint), 0)
		for y in spread(a - 3.2, b + 3.2, 4.65):
			for s in (-1, 1):
				part.box((18.6 + s * 12.45, y, 0.4), (0.7, 0.5, 18.5), PALE, tuple(c * 0.85 for c in tint), 0)
			part.bar((31.0, y, -9.0), (25.1, y, -15.9), 0.5, 0.6, PALE, (0, 1, 0), tuple(c * 0.8 for c in tint), 0)
		part.box((18.6, mid, 14.2), (18.0, 20.6, 1.4), STEEL, 0.55, 0.12)
		for j in range(4):
			y = mid + 7.5 - 5.0 * j
			part.box((18.6, y, 15.05), (17.4, 4.7, 0.6), PALE, tuple(c * v for c, v in zip(brick, plate_tint(random.Random(f'hatch-{k}-{j}'), 1.0))), 0)
			for x in (-6.0, -2.0, 2.0, 6.0):
				part.box((18.6 + x, y, 15.4), (0.35, 4.3, 0.24), PALE, tuple(c * 0.85 for c in brick), 0)
		if k % 2 == 0:
			rungs(part, (31.0, b + 1.4, -8.0), (31.0, b + 1.4, 10.6), (0, 1, 0), 0.9, 10, 0.06, (0.35, 0, 0))
		railing(part, [(29.2, a - 1.8, 14.0), (29.2, b + 1.8, 14.0)], 1.1, 4.3, 0.06)
		window_row(part, (31.04, a - 2.2, 8.6), (31.04, a - 2.2, 8.6), 1, (0.9, 0.9), (1, 0, 0))
		part.box((5.8, mid, -8.0), (2.4, 12.0, 5.0), STEEL, 0.5, 0.3)
		part.box((5.8, mid, 8.0), (2.4, 12.0, 4.0), STEEL, 0.5, 0.3)
		if k in (0, 2, 4):
			part.box((18.6, mid, -27.4), (5.0, 11.0, 1.2), STEEL, 0.55, 0.2)
			for dy in (-3.4, 3.4):
				part.cylinder((18.6, mid + dy, -27.0), (18.6, mid + dy, -15.0), 0.95, STEEL, 8, 0.95)
				part.cylinder((18.6, mid + dy, -21.5), (18.6, mid + dy, -14.8), 1.4, PALE, 10, 0.7, 0.15)
				part.cylinder((18.6, mid - dy * 0.9, -26.4), (18.6, mid + dy, -16.4), 0.35, STEEL, 6, 0.7)
				part.cylinder((18.6, mid + dy, -25.0), (23.5, mid + dy, -15.6), 0.4, STEEL, 6, 0.7)
		ship.add(part, mirror=True)
	part = ship.part()
	part.bar((30.2, fore - 0.5, 14.0), (30.2, fore - pitch * 4 - long + 0.5, 14.0), 0.8, 0.5, STEEL, tint=0.6, bevel=0.08)
	crane = 31.5
	for dy in (-3.0, 3.0):
		part.bar((30.2, crane + dy * 1.4, 14.3), (30.2, crane + dy, 23.5), 0.9, 1.1, OCHRE, (0, 1, 0), 0.85, 0.1)
		for x in spread(2.0, 29.0, 4.5):
			part.cylinder((x, crane - 3.0, 23.0), (x + (2.2 if dy > 0 else -2.2), crane + 3.0, 23.0), 0.14 if dy > 0 else 0.13, STEEL, 4, 0.7)
	part.box((30.2, crane, 14.5), (1.6, 10.6, 0.9), STEEL, 0.6, 0.12)
	part.cylinder((30.2, crane - 4.0, 15.2), (30.2, crane + 3.2, 22.8), 0.2, STEEL, 6, 0.7)
	railing(part, [(31.2, crane + 3.8, 24.2), (0.5, crane + 3.8, 24.2)], 1.1, 4.0, 0.06)
	ship.add(part, mirror=True)
	part = ship.part()
	for dy in (-3.0, 3.0):
		part.bar((31.4, crane + dy, 23.4), (-31.4, crane + dy, 23.4), 1.1, 1.5, OCHRE, tint=0.85, bevel=0.12)
	part.box((12.0, crane, 24.6), (5.0, 7.4, 1.4), PALE, 0.8, 0.2)
	part.box((12.0, crane, 22.2), (3.0, 3.4, 2.0), STEEL, 0.6, 0.2)
	wheelhouse(ship, part, [(10.7, crane + 6.2), (13.3, crane + 6.2), (13.3, crane + 4.0), (10.7, crane + 4.0)], 20.9, 22.6, 0.05,
	           [True, True, False, True], 0.12, 1.4, 0.4)
	part.cylinder((11.4, crane, 21.4), (11.4, crane, 17.4), 0.08, STEEL, 4)
	part.cylinder((12.6, crane, 21.4), (12.6, crane, 17.4), 0.08, STEEL, 4)
	part.box((12.0, crane, 17.2), (3.2, 1.4, 0.7), OCHRE, 0.9, 0.1)
	ship.add(part)

	# Radiators from the magazine, and the manoeuvring engines on their booms, outboard of the plate.
	part = ship.part()
	for s in (-1, 1):
		radiator(part, (14.6, -68.0 + s * 0.1, s * 5.4), 23.9, 21.0, s * 0.28, 1.6, 0.35)
		part.bar((4.0, -68.0, s * 2.0), (16.0, -68.0, s * 5.6), 1.4, 1.4, STEEL, tint=0.55, bevel=0.15)
	part.bar((17.0, -89.5, 0), (31.0, -87.5, 0), 4.0, 5.0, STEEL, tint=0.55, bevel=0.5)
	part.cylinder((17.0, -86.5, 4.0), (30.0, -86.5, 1.5), 0.5, STEEL, 8, 0.7)
	part.cylinder((17.0, -86.5, -4.0), (30.0, -86.5, -1.5), 0.5, STEEL, 8, 0.7)
	pod = [(-92.0, 2.9, 6.9), (-90.6, 3.5, 7.7), (-83.6, 3.5, 7.7), (-82.2, 2.7, 6.7)]

	def pod_corners(y):
		w, h = curve(pod, y)
		return [(32.4 + x, z, r) for x, z, r in octagon(w, h, -h, (1.2, 1.2), (1.2, 1.2), 0.3)]

	body = Loft(part, [-82.2, -83.6, -85.9, -88.3, -90.6, -92.0], pod_corners, cell=4.0)
	body.plate((1, 3), 0.05, 0.05, 'carrier-pod', lambda flat, y, rng: (PALE, plate_tint(rng)), 0.0, breaks=(-83.6, -90.6))
	part.paint(body.caps, STEEL, 0.5)
	for z in (-3.9, 3.9):
		engine_mount(ship, part, (32.4, -99.0, z), 2.9, 5.8, -92.0, True, 32, 2)
	jet_block(ship, part, (36.192, -87.0, 0), (1.6, 3.4, 3.0), 0.56, ((1, 0, 0),))
	jet_block(ship, part, (33.6, -87.0, 8.4), (3.2, 3.2, 1.8), 0.56, ((0, 0, 1),))
	jet_block(ship, part, (33.6, -87.0, -8.4), (3.2, 3.2, 1.8), 0.56, ((0, 0, -1),))
	ship.add(part, mirror=True)

	# The crew's hull: living decks behind, the head before, and the bridge over both.
	hull = [(81.5, 13.0, 8.5, -11.5), (84.5, 17.5, 11.5, -14.5), (108.0, 17.5, 11.5, -14.5), (111.0, 14.5, 8.5, -12.5),
	        (122.0, 14.5, 7.5, -12.5), (131.0, 11.5, 2.5, -10.5), (134.5, 9.4, -0.6, -9.2)]

	def hull_corners(y):
		w, top, bottom = curve(hull, y)
		return octagon(w, top, bottom, (4.0, 3.6), (5.0, 5.0), 0.9)

	def hull_look(flat, y, rng):
		if 108.0 < y < 111.0:
			return OCHRE, plate_tint(rng)
		return PALE, plate_tint(rng, 0.6 if flat == 3 else PLATE)

	part = ship.part()
	Loft(part, spread(134.5, 81.5, 2.65), hull_corners, cell=6.0).plate((2, 4), gap, lift, 'carrier-hull', hull_look, 0.6,
	                                                                   breaks=(108.0, 111.0))
	nose = Loft(part, [139.8, 138.8, 137.0, 134.0], lambda y: octagon(
	    *curve([(134.0, 9.3, -0.7, -9.1), (137.0, 8.6, -1.7, -8.6), (139.8, 5.8, -3.6, -6.9)], y),
	    (2.2, 2.0), (2.8, 2.8), 0.6))
	part.paint([f for row in nose.grid for f in row] + nose.caps, PALE, dark)
	part.box((0, 139.6, -5.2), (7.0, 0.6, 1.3), STEEL, 0.5, 0.12)
	part.box((0, 139.75, -5.2), (6.2, 0.5, 0.8), GLASS, 1.0, 0.06)
	for w, ahead, aft, low, high in ((13.0, 106.5, 83.5, 11.0, 14.8), (10.5, 104.0, 84.0, 14.7, 18.3), (8.0, 101.5, 84.5, 18.2, 21.4)):
		tier(part, w, ahead, aft, low, high)
		for s in (-1, 1):
			cut = min(w * 0.35, (ahead - aft) * 0.3)
			window_row(part, (s * (w + 0.02), ahead - cut - 1.2, (low + high) / 2 + 0.2), (s * (w + 0.02), aft + 1.2, (low + high) / 2 + 0.2),
			           round((ahead - aft - cut) / 1.9), (0.7, 0.9), (s, 0, 0), frame=False)
			railing(part, [(s * (w - 0.3), aft + 0.5, high + 0.1), (s * (w - 0.3), ahead - cut, high + 0.1)], 1.1, 3.0, 0.05)
		window_row(part, (0.65 - w * 0.65, ahead + 0.02, (low + high) / 2 + 0.2), (w * 0.65 - 0.65, ahead + 0.02, (low + high) / 2 + 0.2),
		           round(w * 0.65), (0.7, 0.9), (0, 1, 0), frame=False)
	wheelhouse(ship, part, [(-3.6, 100.0), (3.6, 100.0), (6.4, 97.2), (6.4, 91.0), (-6.4, 91.0), (-6.4, 97.2)], 22.2, 24.0, 0.06,
	           [True, True, True, False, True, True], 0.2, 1.6, 0.6, CARRIER_EYE)
	part.box((0, 93.4, 21.75), (31.0, 3.2, 0.4), PALE, 0.8, 0.08)
	for s in (-1, 1):
		railing(part, [(s * 6.8, 94.9, 21.95), (s * 15.4, 94.9, 21.95), (s * 15.4, 91.9, 21.95), (s * 6.8, 91.9, 21.95)], 1.1, 2.0, 0.05)
		part.box((s * 14.4, 93.4, 22.6), (1.0, 1.2, 1.3), STEEL, 0.6, 0.08)
		part.bar((s * 14.0, 93.4, 21.7), (s * 8.0, 93.4, 18.8), 0.3, 0.45, STEEL, (0, 1, 0), 0.6, 0.04)
		# Cabins along the decks, and the doors below them.
		for z in (5.6, 2.0, -1.6):
			window_row(part, (s * 17.6, 106.0, z), (s * 17.6, 87.0, z), 12, (0.8, 1.0), (s, 0, 0), frame=False)
		window_row(part, (s * 14.6, 120.0, 1.2), (s * 14.6, 113.0, 1.2), 5, (0.8, 1.0), (s, 0, 0), frame=False)
		airlock(part, (s * 17.58, 96.5, -6.6), (s, 0, 0), 2.4)
		# A bay for the ship's boats.
		part.box((s * 14.5, 115.5, -4.2), (0.8, 9.4, 6.0), STEEL, 0.5, 0.12)
		for j in range(6):
			part.box((s * 14.75, 115.5, -6.5 + 0.92 * j), (0.6, 8.6, 0.8), OCHRE, 0.8, 0.08)
		for j in range(3):
			lamp = aim((s * (5.6 + 1.1 * j), 138.9 - 0.95 * j, -5.2), (0.2 * j * s, 1, 0))
			part.lathe([(-1.2, 0.45), (0.2, 0.45), (0.2, 0.36), (-0.1, 0.2), (-0.1, 0)], 10, lamp, STEEL, 0.95)
			part.lathe([(0.06, 0.34), (0.14, 0.34), (0.18, 0)], 10, lamp, LIT, 1.0)
	part.cylinder((0, 92.6, 24.4), (0, 92.6, 27.95), 0.2, STEEL, 8)
	part.bar((-2.6, 92.6, 27.0), (2.6, 92.6, 27.0), 0.2, 0.2, STEEL, bevel=0.03)
	part.box((0, 92.6, 26.2), (3.4, 0.5, 0.4), PALE, 0.95, 0.06)
	dish(part, (-4.0, 93.2, 25.7), (-0.4, 0.5, 0.7), 1.5)
	part.cylinder((-4.0, 93.2, 24.3), (-4.0, 93.2, 25.7), 0.16, STEEL, 8)
	dish(part, (8.0, 86.5, 23.6), (0.5, -0.6, 0.6), 2.2)
	part.cylinder((7.0, 86.5, 21.3), (8.0, 86.5, 23.6), 0.22, STEEL, 8)
	part.lathe([(0, 1.1)] + [(0.3 + 0.9 * math.sin(a), 1.1 * math.cos(a)) for a in (0, 0.4, 0.8, 1.2)] + [(1.2, 0)], 18,
	           Matrix.Translation((4.2, 93.0, 24.4)), PALE, 0.95)
	# On the foredeck: a stores hatch, and vents either side of it.
	slope = Matrix.Rotation(math.atan2(-1.0, 11.0), 4, 'X')
	part.box((0, 0, 0.1), (7.4, 6.0, 0.7), STEEL, 0.55, 0.1, Matrix.Translation((0, 116.5, 8.0)) @ slope)
	for s in (-1, 1):
		part.box((s * 1.75, 0, 0.35), (3.3, 5.4, 0.6), OCHRE, 0.78, 0.1, Matrix.Translation((0, 116.5, 8.0)) @ slope)
		vent(part, (s * 7.2, 116.5, 8.1), (3.4, 4.6, 0.5), slope, 7)
	ship.add(part)
	part = ship.part()
	jet_block(ship, part, (15.6, 125.5, -4.0), (4.4, 4.4, 3.2), 0.62, ((1, 0, 0), (0, 0, 1), (0, 0, -1), (0, 1, 0)))
	ship.add(part, mirror=True)
	return ship


def make_button():
	# Facing along the nose's way, its middle where the frame's front is, in metres.
	materials = [DARK, LENS]
	part = Part(materials)
	face = aim((0, 0, 0), (0, 1, 0))
	part.box((0, 0, 0), BUTTON_CAP, DARK, 1.0, 0.0015, face)
	part.box((0, 0, BUTTON_CAP[2] / 2), BUTTON_LENS, LENS, 1.0, 0.0006, face)
	write_control('cabin-button', part, materials)


def make_switch():
	# The rocker of the lamps' switch, faced as the button is, its lens in its upper half, which is in while they are on.
	materials = [DARK, LENS]
	part = Part(materials)
	face = aim((0, 0, 0), (0, 1, 0))
	part.box((0, 0, 0), SWITCH_ROCKER, DARK, 1.0, 0.002, face)
	part.box((0, SWITCH_ROCKER[1] * 0.28, SWITCH_ROCKER[2] / 2), SWITCH_LENS, LENS, 1.0, 0.0006, face)
	write_control('cabin-switch', part, materials)


def make_lever():
	# The lever of the landing gear, its pivot at its origin, out from its face as the switch is: a shaft to a wheel, the
	# old sign for it, with its lens in the hub towards the pilot.
	materials = [DARK, LENS]
	part = Part(materials)
	face = aim((0, 0, 0), (0, 1, 0))
	(length, r), (wheel, width) = LEVER_SHAFT, LEVER_WHEEL
	def at(*p):
		return face @ Vector(p)
	part.cylinder(at(0, 0, 0), at(0, 0, length), r, DARK, 10, 1.4)
	part.cylinder(at(-width / 2, 0, length), at(width / 2, 0, length), wheel, DARK, 20, 1.0, 0.003)
	part.box((0, 0, length + wheel), LEVER_LENS, LENS, 1.0, 0.0006, face)
	write_control('cabin-lever', part, materials)


def write_control(name, part, materials):
	# A model of a cabin's control, one part, moved and lit by the game.
	bmesh.ops.triangulate(part.bm, faces=part.bm.faces)
	mesh = bpy.data.meshes.new(name)
	part.bm.to_mesh(mesh)
	part.bm.free()
	for layer in ('tint', 'edge'):
		mesh.attributes.remove(mesh.attributes[layer])
	for mat in materials:
		mesh.materials.append(make_material(mat))
	bpy.context.scene.collection.objects.link(bpy.data.objects.new(mesh.name, mesh))
	write_model(mesh.name)


SHIPS = {
    'starter-a': make_starter,
    'trader-long-haul-a': make_trader,
    'freighter-medium-a': make_freighter,
    'pulse-carrier-a': make_carrier,
}
CONTROLS = {'cabin-button': make_button, 'cabin-switch': make_switch, 'cabin-lever': make_lever}

def write_library():
	# The library's files for the materials, as the game reads them.
	folder = os.path.join(ART, 'materials', 'ships')
	os.makedirs(folder, exist_ok=True)
	for name, (what, colour, metallic, roughness, _, emitted) in MATERIALS.items():
		if name == GLASS:
			program = 'glass'
			# Traced, it would mirror the cabin across the view ahead, its screens upside down: it keeps the sky's.
			values = [('tint', (*GLASS_TINT, 1)), ('surface', (roughness, 0, 0, 0)), ('reflectionRoughness', (0, 0, 0, 0))]
		else:
			program = 'mesh'
			values = [('baseColor', (*colour, 1)), ('metallicRoughness', (metallic, roughness, 0, 0))]
			if emitted:
				values.append(('emissive', emitted))
		with open(os.path.join(folder, name + '.material.yaml'), 'w') as f:
			f.write(f'# {what}.\n# Written by scripts/make-ship-models.py.\nversion: 1\nprogram: {program}\nparameters:\n')
			for key, value in values:
				f.write(f"  - name: {key}\n    value: [{', '.join(f'{v:g}' for v in value)}]\n")
			if name.startswith('ship-screen-'):
				f.write(f"textures:\n  - {{slot: emissive, screen: {name.removeprefix('ship-screen-')}}}\n")


def main():
	write_library()
	for name in (sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else (*SHIPS, *CONTROLS)):
		bpy.ops.wm.read_factory_settings(use_empty=True)
		if name in CONTROLS:
			CONTROLS[name]()
		else:
			SHIPS[name]().export()


main()
