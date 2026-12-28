"""Paints the look of the mortar remake into one picture, for weapons_glb.py: its colours, the soft shade where parts meet
and the sheen of its materials, lit evenly from all around and a little more from above. The other remakes came with a
picture like that. This one only has plain colours.

blender -b --factory-startup --python-exit-code 3 --python mortar_bake.py -- <folder of the remakes> <out folder> [samples] [size]

Writes mortar_all.blend and mortar_all.png into the out folder, and leaves the folder of the remakes as it is."""
import math
import os
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True
import bmesh
import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

SHARES = 6  # finding out what can be seen is slow, so this many processes share the faces
start = time.time()


def say(*text):
    print(*text, f'({time.time() - start:.0f} s)', flush=True)


def open_mortar(remakes):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=os.path.join(remakes, r'Blender_Astra_08_Mortar_v03\MortarGun.glb'))
    rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE')
    gun = next(o for o in bpy.data.objects if o.type == 'MESH' and o.vertex_groups)
    rig.data.pose_position = 'REST'
    for other in [o for o in bpy.data.objects if o not in (rig, gun)]:
        bpy.data.objects.remove(other)
    return gun


def directions(count):
    """Spread evenly over a ball."""
    heights = [1 - (2 * i + 1) / count for i in range(count)]
    return [Vector((math.cos(i * 2.399963) * math.sqrt(1 - z * z), math.sin(i * 2.399963) * math.sqrt(1 - z * z), z))
            for i, z in enumerate(heights)]


def look_outside(mesh, faces):
    """How much of the outside each face sees from its front and from its back, past the rest of its own moving part."""
    few, many = directions(40), directions(500)  # many for the ones that see nothing in the few, or only from the back
    corners = [v.co.copy() for v in mesh.vertices]
    bone_of = [max(v.groups, key=lambda g: g.weight).group for v in mesh.vertices]
    part_of = [bone_of[face.vertices[0]] for face in mesh.polygons]
    trees = {part: BVHTree.FromPolygons(corners, [tuple(face.vertices) for face in mesh.polygons
                                                  if part_of[face.index] == part]) for part in set(part_of)}
    seen = np.zeros((len(faces), 2))
    for row, index in enumerate(faces):
        face = mesh.polygons[index]
        normal, cast = face.normal, trees[part_of[index]].ray_cast
        ends = [corners[v] for v in face.vertices]
        middle = (ends[0] + ends[1] + ends[2]) / 3
        spots = [middle] + [middle.lerp(end, .9) for end in ends]
        spots += [middle.lerp((ends[i] + ends[i - 1]) / 2, .9) for i in range(3)]
        for rays in (few, many):
            free = [0, 0]
            for spot in spots:
                front, back = spot + normal * 2e-4, spot - normal * 2e-4
                for ray in rays:
                    behind = ray.dot(normal) <= 0
                    if cast(back if behind else front, ray, 3)[0] is None:
                        free[behind] += 1
            if free[0]:
                break
        seen[row] = np.array(free) / (len(spots) * len(rays) / 2)
    return seen


remakes, out, *options = sys.argv[sys.argv.index('--') + 1:]
gun = open_mortar(remakes)
mesh = gun.data

if options[:1] == ['share']:  # this is one of the processes that are started below
    faces = range(int(options[1]), len(mesh.polygons), SHARES)
    np.savez(os.path.join(out, options[1] + '.npz'), faces=np.array(faces), seen=look_outside(mesh, faces))
    sys.exit()

samples, size = (int(given) for given in options + ['12', '2048'][len(options):])
seen = np.full((len(mesh.polygons), 2), np.nan)
with tempfile.TemporaryDirectory() as folder:
    workers = [subprocess.Popen([bpy.app.binary_path, '-b', '-t', '1', '--factory-startup', '--python-exit-code', '3',
                                 '--python', os.path.abspath(__file__), '--', remakes, folder, 'share', str(i)],
                                stdout=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
               for i in range(SHARES)]
    assert not any([worker.wait() for worker in workers]), 'one of the processes failed'
    for i in range(SHARES):
        with np.load(os.path.join(folder, f'{i}.npz')) as share:
            seen[share['faces']] = share['seen']
assert not np.isnan(seen).any()
say('LOOKED OUTSIDE')

# The game shows both sides of a face, but the painting only does the front: turn the faces that show their back.
front, back = seen.T
turned = back > front
normals = np.array([corner.vector for corner in mesh.corner_normals])
normals[np.repeat(turned, 3)] *= -1
mesh.attributes.new('open', 'FLOAT', 'FACE').data.foreach_set('value', seen.max(1).astype('f'))
mesh.attributes.new('was', 'FLOAT_VECTOR', 'CORNER').data.foreach_set('vector', normals.ravel().astype('f'))

# In a .glb, faces that meet have corners of their own. Join those, so that neighbours stay together in the picture.
joined = bmesh.new()
joined.from_mesh(mesh)
joined.faces.ensure_lookup_table()
bmesh.ops.reverse_faces(joined, faces=[joined.faces[i] for i in np.flatnonzero(turned)])
bmesh.ops.remove_doubles(joined, verts=joined.verts, dist=2e-6)
joined.to_mesh(mesh)
joined.free()
count = len(mesh.polygons)
assert len(mesh.loops) == count * 3
normals = np.empty(count * 9, 'f')
mesh.attributes['was'].data.foreach_get('vector', normals)
mesh.normals_split_custom_set(normals.reshape(-1, 3).tolist())
light = np.empty(count, 'f')
mesh.attributes['open'].data.foreach_get('value', light)
shows = light > 0

scene = bpy.context.scene
bpy.ops.object.select_all(action='DESELECT')
bpy.context.view_layer.objects.active = gun
gun.select_set(True)
old = mesh.uv_layers[0].name  # adding a layer makes references to the others go stale
mesh.uv_layers.active = mesh.uv_layers.new(name='Atlas')
mesh.uv_layers[old].active_render = True
for material in mesh.materials:  # its pictures keep using the old layer, whichever is active
    tree = material.node_tree
    layer = tree.nodes.new('ShaderNodeUVMap')
    layer.uv_map = old
    material.use_backface_culling = False
    for node in tree.nodes:
        if node.type == 'TEX_IMAGE':
            tree.links.new(layer.outputs[0], node.inputs['Vector'])


def edit(work):
    """Only the faces that can be seen."""
    scene.tool_settings.mesh_select_mode = False, False, True
    mesh.vertices.foreach_set('select', np.zeros(len(mesh.vertices), bool))
    mesh.edges.foreach_set('select', np.zeros(len(mesh.edges), bool))
    mesh.polygons.foreach_set('select', shows)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.uv.select_all(action='SELECT')
    work()
    bpy.ops.object.mode_set(mode='OBJECT')


def get_uvs():
    uvs = np.empty(count * 6)
    mesh.uv_layers['Atlas'].data.foreach_get('uv', uvs)
    return uvs.reshape(-1, 2)


def set_uvs(uvs):
    mesh.uv_layers['Atlas'].data.foreach_set('uv', uvs.ravel())


edit(lambda: bpy.ops.uv.smart_project(angle_limit=1.15, island_margin=.0008, area_weight=0, correct_aspect=True,
                                      scale_to_bounds=False))

# Find the corners that belong to the same piece of the picture...
uvs = get_uvs()
vertices = np.empty(count * 3, int)
mesh.loops.foreach_get('vertex_index', vertices)
above = list(range(count * 3))


def top(corner):
    while above[corner] != corner:
        above[corner] = above[above[corner]]
        corner = above[corner]
    return corner


first = {}
for corner, place in enumerate(zip(vertices.tolist(), *np.round(uvs, 6).T.tolist())):
    if shows[corner // 3]:
        above[top(corner)] = top(first.setdefault(place, corner))
for face in range(count):
    above[top(face * 3 + 1)] = top(face * 3)
    above[top(face * 3 + 2)] = top(face * 3)
piece = np.unique([top(corner) for corner in range(count * 3)], return_inverse=True)[1]
pieces = piece.max() + 1

# ...and make the pieces smaller that hardly get any light, as nobody sees much of them.
area = np.array([face.area for face in mesh.polygons])
piece_light = np.bincount(piece[::3], light * area, pieces) / np.maximum(np.bincount(piece[::3], area, pieces), 1e-12)
scale = np.clip((piece_light / .12) ** .5, .1, 1)
middle = np.stack([np.bincount(piece, uvs[:, k], pieces) / np.bincount(piece, minlength=pieces) for k in (0, 1)], 1)
set_uvs(middle[piece] + (uvs - middle[piece]) * scale[piece][:, None])
edit(lambda: bpy.ops.uv.pack_islands(udim_source='CLOSEST_UDIM', rotate=True, rotate_method='AXIS_ALIGNED', scale=True,
                                     margin_method='FRACTION', margin=.0015, shape_method='CONCAVE'))
uvs = get_uvs() * .985
uvs[np.repeat(~shows, 3)] = .9965  # the faces that can't be seen share a black spot in a corner that is kept free
set_uvs(uvs)
say('UNWRAPPED', len(np.unique(piece[::3][shows])), 'pieces;', (~shows).sum(), 'faces that cannot be seen')

image = bpy.data.images.new('Mortar_BaseColor', size, size, alpha=False, float_buffer=False)
image.colorspace_settings.name = 'sRGB'
for material in mesh.materials:
    target = material.node_tree.nodes.new('ShaderNodeTexImage')
    target.image = image
    material.node_tree.nodes.active = target

world = scene.world = bpy.data.worlds.new('even light')
world.use_nodes = True
nodes, links = world.node_tree.nodes, world.node_tree.links
nodes.clear()
place, split, brightness = (nodes.new('ShaderNode' + kind) for kind in ('TexCoord', 'SeparateXYZ', 'MapRange'))
background, output = nodes.new('ShaderNodeBackground'), nodes.new('ShaderNodeOutputWorld')
for name, value in (('From Min', -1), ('From Max', 1), ('To Min', .65), ('To Max', 1.25)):
    brightness.inputs[name].default_value = value
background.inputs['Color'].default_value = 1, 1, 1, 1
links.new(place.outputs['Generated'], split.inputs[0])
links.new(split.outputs['Z'], brightness.inputs['Value'])
links.new(brightness.outputs[0], background.inputs['Strength'])
links.new(background.outputs[0], output.inputs[0])

scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = samples
scene.cycles.max_bounces = 3
scene.cycles.diffuse_bounces = scene.cycles.glossy_bounces = 2
scene.cycles.use_adaptive_sampling = False
scene.render.bake.margin = 4
scene.render.bake.use_clear = True

# Many pieces are only a pixel or two wide. Four paintings, each a quarter of a pixel aside, give those smooth edges.
total, one = np.zeros(size * size * 4), np.empty(size * size * 4, 'f')
for turn, aside in enumerate(((-.25, -.25), (.25, -.25), (-.25, .25), (.25, .25))):
    set_uvs(uvs + np.array(aside) / size)
    scene.cycles.seed = turn
    bpy.ops.object.bake(type='COMBINED', pass_filter={'DIRECT', 'INDIRECT', 'DIFFUSE', 'GLOSSY', 'EMIT'})
    image.pixels.foreach_get(one)
    total += one
    say('PAINTED', turn + 1, 'of 4')
set_uvs(uvs)
image.pixels.foreach_set((total / 4).astype('f'))
image.update()
image.filepath_raw = os.path.join(out, 'mortar_all.png')
image.file_format = 'PNG'
image.save()
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(out, 'mortar_all.blend'), copy=True)
say('SAVED')
