"""Makes the plugin's weapon files from the Blender files of the weapon remakes, without changing those.

blender -b --factory-startup --python-exit-code 3 --python weapons_glb.py -- <folder of the remakes> <out folder> <weapon>...

The objects get the names of the parts that they replace, which is how the plugin finds out what moves with what. The
mortar needs mortar_bake.py first."""
import math
import os
import sys

sys.dont_write_bytecode = True
import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.geometry import barycentric_transform

WEAPONS = {  # the game's model: the remake's file, and the name of the game's part for each of its objects
    'disc': (r'Blender_Astra_01\astra_model_v03\disc_game.blend', {'DiscLauncher': 'Disc Launcher', 'Disc': 'Disc'}),
    'grenadeL': (r'Blender_Astra_02_GL_v02\gl_game.blend', {
        'GrenadeLauncher': 'Grenade Launcher', 'Barrel': 'Grenade Barrel', 'ReloadHandle': 'Reload Handle', 'Pin': 'Pin'}),
    'energygun': (r'Blender_Astra_03_Blaster_v03\blaster_game.blend', {'Blaster': 'Energy Pulse'}),
    'shotgun': (r'Blender_Astra_04_ELF_v02\elf_game.blend', {'ELF': 'Shotgun'}),
    'sniper': (r'Blender_Astra_05_Laser_v03\laser_game.blend', {'LaserRifle': 'Sniper'}),
    'plasma': (r'Blender_Astra_06_Plasma_v04\plasma_game.blend', {
        'PlasmaGun': 'Plasma', 'Barrel': 'Bottom Barrel', 'Cell': 'Ammo'}),
    'chaingun': (r'Blender_Astra_07_Chaingun_v06\chaingun_game.blend', {}),  # its names fit already
    'mortargun': (r'Blender_Astra_08_Mortar_v03\MortarGun.glb', {
        'Weapon': 'Mortar Gun', 'Guidance': 'Guidance', 'Cylinder': 'Cylinder', 'Barrel': 'Barrel'})}


def open_remake(path, names):
    bpy.ops.wm.open_mainfile(filepath=path, load_ui=False)
    for image in bpy.data.images:  # some still point at the folder that the remake was made in
        beside = os.path.join(os.path.dirname(path), 'textures', os.path.basename(image.filepath.replace('/', os.sep)))
        if image.source == 'FILE' and os.path.isfile(beside):
            image.filepath = beside
            image.reload()
    for old, new in names.items():
        bpy.data.objects[old].name = new


def animate_blaster_display():
    """The game's blaster has nine pictures, rpulse01 to rpulse09, that take turns: a pulse runs along it. This is the
    remake's own waveform (from its build_blaster.py), with its burst in another place for each of them. The plugin
    shows the faces whose material is named like the picture that has its turn in the game."""
    middle_x, reach, middle_y, middle_z, half_length, half_height = .003, .0886, -.0875, .247, .052, .0135
    gun = bpy.data.objects['Energy Pulse']
    vertices = [gun.matrix_world @ v.co for v in gun.data.vertices]
    faces = [[vertices[i] for i in face.vertices] for face in gun.data.polygons]
    faces = [f for f in faces if all(abs(abs(v.x - middle_x) - reach) < 3e-4 and abs(v.y - middle_y) < half_length + .001
                                     and abs(v.z - middle_z) < half_height + .001 for v in f)]
    assert faces, 'the display is not where it was'

    width, height = 256, 64
    y = (np.arange(width) + .5) / width * 2 * half_length - half_length
    z = ((np.arange(height) + .5) / height * 2 * half_height - half_height)[:, None]
    mix = lambda share, a, b: np.array(a) + (np.array(b) - np.array(a)) * share[..., None]
    mesh = bpy.data.meshes.new('Display')
    corners, triangles, uvs, materials = [], [], [], []
    for turn in range(9):
        burst = np.exp(-2500 * (y - (turn / 4 - 1) * (half_length + .02)) ** 2)
        away = abs(z - (.0015 + .0085 * burst) * np.sin((y + middle_y) * 520))
        line, halo = (np.clip(1 - away / size, 0, 1) for size in (.0016, .0045))
        glow = mix(line, mix(halo * .7, (.1, .018, 0), (.45, .1, .005)), (1, .55, .15))
        image = bpy.data.images.new(f'rpulse{turn + 1:02}', width, height)
        curve = np.where(glow < .0031308, glow * 12.92, 1.055 * np.maximum(glow, 1e-9) ** (1 / 2.4) - .055)
        image.pixels.foreach_set(np.concatenate([curve, np.ones((height, width, 1))], 2).astype('f').ravel())
        image.pack()

        material = bpy.data.materials.new(image.name)
        material.use_nodes = True
        surface = next(n for n in material.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
        picture = material.node_tree.nodes.new('ShaderNodeTexImage')
        picture.image = image
        material.node_tree.links.new(picture.outputs['Color'], surface.inputs['Emission Color'])
        surface.inputs['Emission Strength'].default_value = 1
        surface.inputs['Base Color'].default_value = .025, .02, .018, 1
        surface.inputs['Roughness'].default_value = .15
        mesh.materials.append(material)
        for face in faces:
            triangles.append(range(len(corners), len(corners) + len(face)))
            materials.append(turn)
            for v in face:
                corners.append((v.x + math.copysign(3e-4, v.x), v.y, v.z))  # just in front of the still one
                uvs += [(v.y - middle_y) / half_length / 2 + .5, (v.z - middle_z) / half_height / 2 + .5]
    mesh.from_pydata(corners, [], triangles)
    mesh.polygons.foreach_set('material_index', materials)
    mesh.uv_layers.new(name='UVMap').data.foreach_set('uv', uvs)
    display = bpy.data.objects.new('Display', mesh)
    bpy.context.scene.collection.objects.link(display)
    display.parent = gun


def light_up_plasma_cell():
    """While the game's plasma gun reloads, it switches the cell to its second UV map, which has the cap in glowing
    colours. Here, that map moves the ring on the cap to where the remake's picture has the amber light that is on the
    right of the magazine."""
    gun = bpy.data.objects['Plasma']
    found, spot, _, index = gun.closest_point_on_mesh(gun.matrix_world.inverted() @ Vector((.027, -.1278, .155)))
    assert found, 'the amber light is not where it was'
    face = gun.data.polygons[index]
    amber = barycentric_transform(spot, *(gun.data.vertices[v].co for v in face.vertices),
                                  *(Vector((*gun.data.uv_layers[0].data[i].uv, 0)) for i in face.loop_indices))
    cell = bpy.data.objects['Ammo']
    mesh = cell.data
    rest = mesh.uv_layers[0]
    uvs = np.empty(len(mesh.loops) * 2, 'f')
    rest.data.foreach_get('uv', uvs)
    changed = 0
    for face in mesh.polygons:
        corners = [cell.matrix_world @ mesh.vertices[v].co for v in face.vertices]
        if all(abs(v.y + .28) < 1e-4 and .0265 < math.hypot(v.x + .0015, v.z - .432) < .0375 for v in corners):
            changed += 1
            for corner in face.loop_indices:
                uvs[corner * 2:corner * 2 + 2] = amber[:2]
    assert changed, 'the ring is not where it was'
    mesh.uv_layers.new(name='Reload').data.foreach_set('uv', uvs)
    mesh.uv_layers.active = rest


def open_mortar(folder, names):
    """This remake is one mesh on bones, facing -x: cut it into an object for each bone and put it in the game's place."""
    bpy.ops.wm.open_mainfile(filepath=os.path.join(folder, 'mortar_all.blend'), load_ui=False)
    rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE')
    whole = next(o for o in bpy.data.objects if o.type == 'MESH' and o.vertex_groups)
    rig.data.pose_position = 'REST'
    bpy.context.view_layer.update()
    place = Matrix(((0, 1, 0, -.00346), (-1, 0, 0, -.12248), (0, 0, 1, .18227), (0, 0, 0, 1))) @ whole.matrix_world

    # Everything gets the painted picture, except for the lights, which glow by themselves.
    mesh = whole.data
    painted = bpy.data.materials.new('Mortar_MAT')
    painted.use_nodes = True
    painted.use_backface_culling = False
    picture = painted.node_tree.nodes.new('ShaderNodeTexImage')
    picture.image = bpy.data.images.load(os.path.join(folder, 'mortar_all.png'))
    surface = next(n for n in painted.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    painted.node_tree.links.new(picture.outputs['Color'], surface.inputs['Base Color'])
    lights = bpy.data.materials['GuidanceGreen']
    glows = [mesh.materials[face.material_index] == lights for face in mesh.polygons]
    mesh.materials.clear()
    mesh.materials.append(painted)
    mesh.materials.append(lights)
    mesh.polygons.foreach_set('material_index', glows)
    mesh.uv_layers.remove(mesh.uv_layers['UVMap'])
    for name in ('open', 'was'):
        mesh.attributes.remove(mesh.attributes[name])

    bone_of = [max(v.groups, key=lambda g: g.weight).group for v in mesh.vertices]
    parts = {}
    for group in whole.vertex_groups:
        if group.index not in bone_of:
            continue
        part = whole.copy()
        part.data = mesh.copy()
        bpy.context.scene.collection.objects.link(part)
        part.modifiers.clear()
        part.parent = None
        part.matrix_world = place
        part.name = names[group.name]
        parts[group.name] = part
        cut = bmesh.new()
        cut.from_mesh(part.data)
        bmesh.ops.delete(cut, geom=[v for v in cut.verts if bone_of[v.index] != group.index], context='VERTS')
        cut.to_mesh(part.data)
        cut.free()
        part.vertex_groups.clear()
    assert sum(len(part.data.polygons) for part in parts.values()) == len(mesh.polygons) and set(parts) == set(names)
    for part in parts.values():
        if part != parts['Weapon']:
            part.parent = parts['Weapon']
            part.matrix_parent_inverse = parts['Weapon'].matrix_world.inverted()
            part.matrix_world = place
    for other in [o for o in bpy.data.objects if o not in parts.values()]:
        bpy.data.objects.remove(other)


remakes, out, *weapons = sys.argv[sys.argv.index('--') + 1:]
for weapon in weapons:
    file, names = WEAPONS[weapon]
    if weapon == 'mortargun':
        open_mortar(out, names)
    else:
        open_remake(os.path.join(remakes, file), names)
    if weapon == 'energygun':
        animate_blaster_display()
    if weapon == 'plasma':
        light_up_plasma_cell()
    target = os.path.join(out, weapon + '.glb')
    bpy.ops.export_scene.gltf(filepath=target, export_format='GLB', export_animations=False)
    print('EXPORTED', target, os.path.getsize(target))
