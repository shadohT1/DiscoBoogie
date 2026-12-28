# DiscoBoogie

A plugin for Starsiege: Tribes 1.40 and 1.41 that shows your own models in place of the game's, with the game's animations, lights and fog.

Original author: [Karan](https://github.com/karan283861/)

## Swapping a model

Make a folder named `replacements` beside `Tribes.exe` and put a `.glb` or `.gltf` file in it that has the name of the game's model: `chaingun.glb` takes the place of `chaingun.DTS`. In the game, Insert shows the names of the models on screen and of their parts.

- **Size and place** are the same as those of the game's model while nothing moves.
- **Objects** move with the part of the game's model that has their name. The number at the end of a part's name stands for a distance and can be left out: `Barrel` fits `barrel 32`, and then serves for every distance. Objects without a match go with the object that they're attached to, or else with the main part.
- **Materials** can have a base colour, a normal map, roughness and metalness, and emission, all on the same UV map.
- **Animated pictures:** some parts change their picture in the game, like the blaster's display from `rpulse01.BMP` to `rpulse09.BMP`. An object whose material is named like one of them, such as `rpulse01`, only shows while that picture has its turn.
- **Second UV map:** the game switches some parts to another UV map, like the plasma gun's cell while it reloads. The same UV map of the file is used then, if there is one.

## Tools

These Blender scripts make the files for the eight weapons from their remakes, which aren't in this repository. The mortar needs its picture painted first, which takes a few minutes.

```
blender -b --factory-startup --python-exit-code 3 --python tools/mortar_bake.py -- <folder of the remakes> <out folder>
blender -b --factory-startup --python-exit-code 3 --python tools/weapons_glb.py -- <folder of the remakes> <out folder> mortargun chaingun disc
```
