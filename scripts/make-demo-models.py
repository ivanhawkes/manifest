# Writes Manifest's demonstration model into the art source tree (docs/art-standards.md), with
# Blender, headless, no window:
#
#   blender -b --factory-startup --python scripts/make-demo-models.py
#
# hauler-a is a cargo hauler 23 m long: a nose, a spine carrying six cargo pods in two rows, and an
# engine block with two nozzles, each a solid of revolution about the ship's long axis, dense enough
# (about 75,000 triangles) that the cook's meshlet hierarchy has several levels to stream. It is one
# mesh with three materials, hauler-a-hull, hauler-a-cargo and hauler-a-engine, whose looks are the
# library's (art/source/materials/ships). It stands in for the art repository's export
# (decision D-119) until that repository exists. Nothing is random: the same script makes the same
# files.
import math
import os
import bpy
import bmesh

OUT = os.path.join(
    os.path.dirname(os.path.abspath(__file__)), '..', 'art', 'source', 'models', 'ships', 'hauler-a')
# Rings of a lathed part are about this far apart along its axis, in metres, so its quads stay near
# square at the sides used.
RING_SPACING = 0.12


def lathe(bm, profile, sides, centre, material):
	# A closed solid of revolution about Blender's +Y (the ship's nose), from (y, radius) pairs in
	# order along the axis. Each run between two profile points is split into rings about
	# RING_SPACING apart; a point of radius 0 is a pole, closed by a fan.
	points = [profile[0]]
	for (y0, r0), (y1, r1) in zip(profile, profile[1:]):
		steps = max(1, round(math.hypot(y1 - y0, r1 - r0) / RING_SPACING))
		points += [(y0 + (y1 - y0) * s / steps, r0 + (r1 - r0) * s / steps) for s in range(1, steps + 1)]
	cx, cz = centre
	rings = []
	for y, radius in points:
		if radius == 0.0:
			rings.append([bm.verts.new((cx, y, cz))])
			continue
		rings.append([
		    bm.verts.new((cx + radius * math.cos(2 * math.pi * s / sides), y,
		                  cz + radius * math.sin(2 * math.pi * s / sides))) for s in range(sides)])
	for a, b in zip(rings, rings[1:]):
		for s in range(sides):
			t = (s + 1) % sides
			if len(a) == 1:
				face = bm.faces.new((a[0], b[t], b[s]))
			elif len(b) == 1:
				face = bm.faces.new((a[s], a[t], b[0]))
			else:
				face = bm.faces.new((a[s], a[t], b[t], b[s]))
			face.material_index = material
			face.smooth = True


def rounded(y0, y1, radius, caps=8):
	# A cylinder from y0 to y1 with hemispherical ends, as a lathe profile.
	profile = []
	for c in range(caps + 1):
		angle = math.pi / 2 * c / caps
		profile.append((y0 + radius - radius * math.cos(angle), radius * math.sin(angle)))
	for c in range(caps + 1):
		angle = math.pi / 2 * c / caps
		profile.append((y1 - radius + radius * math.sin(angle), radius * math.cos(angle)))
	return profile


def material(name, colour, metallic, roughness):
	# The library's file of this name holds the look the game draws; these values are Blender's view.
	mat = bpy.data.materials.new(name)
	bsdf = mat.node_tree.nodes['Principled BSDF']
	bsdf.inputs['Base Color'].default_value = (*colour, 1.0)
	bsdf.inputs['Metallic'].default_value = metallic
	bsdf.inputs['Roughness'].default_value = roughness
	return mat


def make_hauler():
	bpy.ops.wm.read_factory_settings(use_empty=True)
	mesh = bpy.data.meshes.new('hauler-a')
	for mat in (material('hauler-a-hull', (0.62, 0.6, 0.56), 0.0, 0.5),
	            material('hauler-a-cargo', (0.8, 0.42, 0.08), 0.0, 0.6),
	            material('hauler-a-engine', (0.3, 0.3, 0.32), 1.0, 0.6)):
		mesh.materials.append(mat)
	hull, cargo, engine = 0, 1, 2

	bm = bmesh.new()
	# The nose: half an ellipsoid on a short neck, its tip at +11.5 m.
	nose = [(7.0 + 4.5 * math.sin(math.pi / 2 * c / 24), 1.5 * math.cos(math.pi / 2 * c / 24))
	        for c in range(25)]
	lathe(bm, [(6.0, 0.0), (6.0, 1.5)] + nose, 96, (0.0, 0.0), hull)
	# The spine, through the pods' rows into the engine block.
	lathe(bm, [(-8.0, 0.0), (-8.0, 0.7), (6.2, 0.7), (6.2, 0.0)], 48, (0.0, 0.0), hull)
	# Six cargo pods, two rows of three either side of the spine.
	for x in (-1.9, 1.9):
		for y in (-5.0, 0.0, 5.0):
			lathe(bm, rounded(y - 2.25, y + 2.25, 1.2), 64, (x, 0.0), cargo)
	# The engine block, then two nozzles flaring aft to -11.5 m, each open at the back to a dark
	# throat, closed by its inner wall.
	lathe(bm, rounded(-10.2, -7.0, 1.4), 96, (0.0, 0.0), hull)
	for x in (-0.8, 0.8):
		lathe(bm, [(-9.6, 0.0), (-9.6, 0.45), (-10.4, 0.5), (-11.5, 0.72), (-11.5, 0.64),
		           (-10.5, 0.42), (-10.3, 0.0)], 48, (x, 0.0), engine)

	bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
	bmesh.ops.triangulate(bm, faces=bm.faces)
	bm.to_mesh(mesh)
	bm.free()
	ship = bpy.data.objects.new('hauler-a', mesh)
	bpy.context.scene.collection.objects.link(ship)

	os.makedirs(OUT, exist_ok=True)
	bpy.ops.export_scene.gltf(
	    filepath=os.path.join(OUT, 'hauler-a.gltf'), export_format='GLTF_SEPARATE', export_yup=True,
	    export_apply=True, export_cameras=False, export_lights=False, export_animations=False,
	    export_texcoords=False, export_image_format='NONE')


make_hauler()
