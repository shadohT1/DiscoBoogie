# DiscoBoogie

A plugin for Starsiege: Tribes 1.40 and 1.41 that shows your own models in place of the game's, with the game's animations, lights and fog.

Original author: [Karan](https://github.com/karan283861/)

## Swapping a model

Make a folder named `replacements` beside `Tribes.exe` and put a `.glb` or `.gltf` file in it that has the name of the game's model: `chaingun.glb` takes the place of `chaingun.DTS`. In the game, Insert shows the names of the models on screen and of their parts.

- **Size and place** are the same as those of the game's model while nothing moves. If you build around an import of that model, leave its object `bounds` in the file, or everything ends up a little off.
- **Objects** move with the part of the game's model that has their name. The number at the end of a part's name stands for a distance and can be left out: `Barrel` fits `barrel 32`, and then serves for every distance. The name of a joint of the game's model works as well, such as `dummy turret`: the object then moves with that joint. Objects without a match go with the object that they're attached to, or else with the main part.
- **Own movement:** if the file has an animation with the name of one of the game's, such as `deploy`, the objects that it moves, and those attached to them, move like in the file instead of with their part. If they're attached to an object named after a joint, that joint carries them along, and so does an object that moves with a part, like a jet with its flame. An empty with the name of a part doesn't: it only tells when to show them. It keeps the game's pace, from its first moment to its last. When to show an object is still up to the game's part. In Blender, put the actions of all objects on NLA tracks named `deploy`, and choose the animation mode "NLA Tracks" on export.
- **Players and others that bend:** an object that is attached to an armature bends with the joints of the game's model, so a new player runs, aims and falls like the game's. Give the bones the names of those joints, and have the model stand like the game's does while nothing moves, arms and legs included. The armors have the joints `VICON` (the hips), `lowerback`, `thorax` (`upperback` in `harmor` and `lfemale`) and `head`, and for the right side `rhumerus`, `rradius`, `rfemur`, `rtibia` and `rfoot`, with an `l` for the left. Other bones go with the nearest one above them that has such a name. An object can have 80 bones, and each corner can follow four. Animations in the file only move objects that don't bend. This takes OpenGL 3.0; without it, the game keeps its own model.
- **Materials** can have a base colour, a normal map, roughness and metalness, and emission, all on the same UV map. A picture with gaps, such as one of hair, needs the alpha mode `MASK`: in Blender, put a Math node set to Round between the picture's alpha and that of the shader.
- **Team skins:** the game shows a skin by changing pictures whose names start with `base.`, such as `base.marmor.bmp` of the medium armor to `blue.marmor.bmp`. Name the material `base.marmor`, and put pictures such as `blue.marmor.png` beside the file: each takes the place of the base colour while the game shows that skin. Skins without a picture look like the file itself.
- **Animated pictures:** some parts change their picture in the game, like the blaster's display from `rpulse01.BMP` to `rpulse09.BMP`. An object whose material is named like one of them, such as `rpulse01`, only shows while that picture has its turn.
- **Parts of the game's model:** all of them make way for yours, except for effects such as the flash of a gun. To keep another one, add an empty with its name after `keep`: `keep steam` leaves the steam of a vent to the game.
- **Second UV map:** the game switches some parts to another UV map, like the plasma gun's cell while it reloads. The same UV map of the file is used then, if there is one.
- **Damage:** the burn marks that the game paints on damaged stations, sensors and turrets don't show on your models.

## Solo test maps

The [missions](missions) folder contains two maps for checking replacements. Each display uses the stock model until its replacement loads. The model files are separate.

1. Close Tribes. In PowerShell, open this project's folder and run `.\missions\New-DBNatureZip.ps1 'D:\Tribes\base\Entities.zip'` with the path to your own game archive. This creates `DBNature.zip` beside the maps and leaves the game archive untouched.
2. Put the two `.mis` files, the two `.dsc` files, `DBAllShapes.cs` and the generated `DBNature.zip` in the game's `base\missions` folder. Keep both maps together. DBAll uses DBNature as its fallback.
3. Start a fresh solo game in **Base → Host Server**. Press **Insert** in game to toggle model names.

| Type | Map | What to look for |
| --- | --- | --- |
| Model Test | DBAll | 109 stationary displays. Nature is ahead, with doors and lifts beyond the trees. Turn around for armor and gear. Base equipment is on the left of spawn and vehicles are on the right. |
| Deathmatch | DBNature | Five plants, four steam vents and two trees directly ahead of spawn. |

Both maps need a stock fallback for Foxtail's missing texture. If you prefer to make the ZIP by hand, take `plant.png` from your own `base\Entities.zip` and put it in a new `DBNature.zip` as the only entry, named `plant@.png` at the root. This uses Bindweed's texture until Foxtail's own model loads. Keep this ZIP local.

## Tools

These Blender scripts make the files for the eight weapons from their remakes, which aren't in this repository. The mortar needs its picture painted first, which takes a few minutes.

```
blender -b --factory-startup --python-exit-code 3 --python tools/mortar_bake.py -- <folder of the remakes> <out folder>
blender -b --factory-startup --python-exit-code 3 --python tools/weapons_glb.py -- <folder of the remakes> <out folder> mortargun chaingun disc
```
