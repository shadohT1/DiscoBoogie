# DiscoBoogie

DiscoBoogie is a Win32 OpenGL plugin for Starsiege: Tribes 1.40 and 1.41. Swap models during play, inspect the parts being drawn and edit an optional FieldHUD layout on 1.40.

Original author: [Karan](https://github.com/karan283861/)

## Install

1. Close Tribes and back up any matching files you have customized. Use a plugin-enabled installation with OpenGL selected.
2. Extract the [beta.4 plugin](https://github.com/shadohT1/DiscoBoogie/releases/download/v0.1.0-beta.4/DiscoBoogie-Plugin-v0.1.0-beta.4.zip) beside `Tribes.exe`. The DLL belongs in `plugins\T1OpenGLMods.dll`. If Windows reports a missing MSVCP140.dll or VCRUNTIME140.dll, install the Microsoft Visual C++ x86 runtime.
3. For a first install, extract the [104 models](https://github.com/shadohT1/DiscoBoogie/releases/download/v0.1.0-beta.1/DiscoBoogie-Models-v0.1.0-beta.1.zip) beside the executable. The pack leaves all five player suits alone. **Upgrading?** Keep your models and [solo maps](https://github.com/shadohT1/DiscoBoogie/releases/download/v0.1.0-beta.1/DiscoBoogie-TestMaps-v0.1.0-beta.1.zip). Replace the plugin, and with FieldHUD also `FieldHUD.acs.cs` from the [beta.4 kit](https://github.com/shadohT1/DiscoBoogie/releases/download/v0.1.0-beta.4/DiscoBoogie-FieldHUD-v0.1.0-beta.4.zip). Your artwork and layout stay as they are.
4. Start Tribes and press **Insert**. Use **Replacements** to compare choices, **On screen** to inspect models, or **HUD Editor** with the [optional FieldHUD kit](docs/FieldHUD.md). Press **Insert** again to resume play.

Stock models may appear briefly at startup. After a fullscreen Alt-Tab, large replacement textures can look softer for a few frames as full detail returns. The game still switches display modes. To roll back, close Tribes, move the DLL out of the plugins folder and restore your backup.

## Editing FieldHUD

In Tribes 1.40 with FieldHUD installed, press **Insert** and select **HUD Editor**. Hover over an unlocked element to see its name. Click it or choose it from the list. Dragging shows its pixel position, and resizing shows its width and height. The labels disappear when you resume play.

You can adjust health, energy, weapons, items, each team's flag and score, the clock, minimap, chat, crosshair and sensor ping independently. The clock uses the same backplate as the script HUD. Its panel and trim follow your clock colors.

### Game modes

Each game mode has its own match panels around the shared clock: Capture the Flag, LT, Capture and Hold, Defend and Destroy, Find and Retrieve, Deathmatch, Team Deathmatch, Multiple Team, Rabbit, Team Rabbit and Training. FieldHUD picks the mode from the mission description, or from the first objective event on a map that has no description on your PC. See [what each mode can show](docs/FieldHUD.md#game-modes).

Under **Preview**, choose a **Game mode** to show and arrange its panels without a server. Capture the Flag, LT and Team Rabbit share one layout. Every other mode keeps its own position, size, colors, lock and snap point for its panels. Layouts saved before this version open unchanged, and the team panels of the other modes start where you put the CTF ones.

### Editing tools

- **Undo** (Ctrl+Z) and **Redo** (Ctrl+Y or Ctrl+Shift+Z) keep up to 64 edits for the current profile. One continuous drag counts as one edit. Switching profiles clears this history.
- **Lock** protects the selected element from dragging, resizing and style changes. Clicks pass through to elements beneath it. Select a locked element from the list to unlock it. Groups skip locked members.
- **Arrow keys** move the selection by one pixel. Hold **Shift** for ten pixels. Nudges bypass snapping and stop at the screen edges.
- **Align** works on two or more unlocked elements. Shift-click to build a group, then align its left, right, top, bottom or center to the gold selection. With at least three panels and enough room, **Horizontal** or **Vertical** distributes the gaps evenly between the two ends.
- **Profiles** lets you keep multiple layouts. Your original layout is **Main**. To try a variation, enter a new name and click **Save as**. This saves a copy and keeps the original profile's last saved version. Save or revert edits before switching to another profile. After switching, click **Save layout** to make it the startup profile.

### Position and appearance

- Click one of the nine **Snap point** dots for the selected element. The cyan ring marks the current choice. **Bottom left** is the default. Click **Off** to move just that element freely, or uncheck **Snap** to disable snapping everywhere. **Save layout** remembers each element's choice. Changing a point leaves the element in place.
- Drag an element or group to move it. A group uses the dragged element's snap point on the group's outer bounds and preserves each member's settings. With **Grid** off, the chosen point aligns within six pixels of screen guides and other panels' edges. Drag the title bar to move the editor.
- Toggle **Grid** and adjust its spacing from 8 to 128 pixels with the slider beside it. Ctrl-click the value for exact entry. With both **Grid** and **Snap** on, dragging aligns the chosen point to the nearest grid line on each axis. You can also drag flush against any screen edge, including Sensor Ping in the top-right corner. **X** and **Y** snap along the axis you change. The grid starts off at 32-pixel spacing each launch. Changing the spacing leaves placed panels where they are.
- Under **Move**, choose **Vitals** for health and energy, **Loadout** for weapons and items, or **Match** for the clock and every panel of the game mode shown. Shift-click panels to add or remove them. Drag any member or change **X** and **Y** to move the group together. **Single** returns to the gold selection. Drag its gold corner or adjust **Size** to scale that element. Size, color and reset always affect only the selected element.
- **Preview** can simulate low health and empty energy, flags or objectives in play, pulsing or steady detection, all alerts, or a match you just joined with no data yet. It works with any **Game mode** and never changes the live match. Pick a weapon to see a five-slot loadout using the installed art. Return both lists to live values or leave the tab to end the simulation. Neither previews nor group membership are saved.
- Click **Accent**, **Panel** or **Text** to change that color and its opacity. The inventory pictures keep their original colors. Low health still shows a warning.
- **Minimap** keeps the player, terrain and markers at the game's map scale. Beyond the mission image, a fine grid fills the rest of the dial. **Tint** multiplies the terrain and marker colors, **Panel** adjusts the grid background and **Border** follows the round or square dial. The editor's gold rectangle is the drag area.
- **Chat** scales the live display, including fonts and icons. **Tint** multiplies its original colors. **Panel** and **Border** start transparent. The game and xChat continue to handle history, scrolling, fades and message colors. The typing box and commander chat keep their own positions.
- **Crosshair** uses the regular reticle in `base\Entities\h_reticle.png`. **Primary** changes the red pixels and **Secondary** changes the yellow pixels in the installed art. **Center** realigns the mark without changing its size or colors. Moving the mark has no effect on aim. The sniper scope and target labels stay in place.
- **Sensor Ping** shows a single broadcast symbol. **Accent** sets its idle color. The symbol pulses red on detection and stays red with a red outline during a full alert. **Panel** and **Border** adjust the background and normal outline.
- **Save layout** writes the elements of every game mode, snap points, locks and profiles to `config\FieldHUD.ini`. Existing layouts retain their settings. Missing snap points default to bottom left. Positions scale with the available screen area. **Revert** restores the current profile's last saved settings. **Reset element** restores the selected element's position, scale, colors and snap point. Save to keep a reset.

Press **Insert** again to resume play. Unsaved edits last for the session. The editor shows sample values outside a match and fills missing flag panels and empty weapon lists for positioning. Edited maps and chat displays need OpenGL framebuffer support. Enlarged maps and chat render into higher resolution textures where supported. The minimap uses a stencil buffer to preserve the game's terrain mask as you resize it. Enlarged bitmap art uses a separate filtered copy. Sensor Ping uses the FieldHUD style even at its default position. The editor leaves play.gui.cs, xChat and the original artwork unchanged.

See [FieldHUD setup](docs/FieldHUD.md) for the 1.40 Core dependencies, artwork list and local build instructions. If OpenGL editing is unavailable, the module can still draw through the normal script controls.

## Swapping a model

Make a folder named `replacements` beside `Tribes.exe` and put a `.glb` or `.gltf` file in it with the name of the game's model. For example, `chaingun.glb` takes the place of `chaingun.DTS`. Press **Insert** and open **On screen** to see each visible game model alongside its replacement. Expand a row to see its parts. Filter by model, replacement or part name. Press Escape in the filter to clear it.

### Comparing replacements

Press **Insert** to open **Replacements**. The category menu starts on **Players**. Pick a category or search across all categories by display name or filename stem, such as `Blaster` or `energygun`. Clear the search to return to the category. Press **Insert** again to return mouse control to the game.

**Installed** uses the matching replacement. **Stock** shows the original Tribes model. Use the arrows or drop-down to try variants, if present. Changes apply live to all instances of that shape on your screen, including DBAll displays. The previous model stays visible while the next one loads.

**Save choices** saves changes across all categories in `replacements\player-models.ini`. **Reset group** returns the selected category to Installed. During a search, **Reset results** affects every match, including rows below the scroll area. Save after resetting to keep the change.

### Adding variants

For a non-player replacement, put alternate GLB or glTF files in `replacements\variants\<shape>\` before starting Tribes. For example, with `replacements\disc.glb` installed, `replacements\variants\disc\Blue.glb` adds **Blue** to the disc launcher. Keep the variant's external textures and matching team pictures alongside it. Only variants in that shape's folder appear on its row.

### Player armor

To add an option, put a skinned GLB fitted for that armor in the corresponding folder before starting Tribes. For example, `replacements\players\larmor\Pilot.glb` adds Pilot to the light male row. The skeletons and resting poses differ. Make a separate fit for each armor. The optional `replacements\players\defaults.ini` file can label the installed models with entries such as `larmor=Pilot` under `[Installed]`.

| Armor | Folder under `replacements\players` |
| --- | --- |
| Light male | `larmor` |
| Light female | `lfemale` |
| Medium male | `marmor` |
| Medium female | `mfemale` |
| Heavy | `harmor` |

### Preparing replacements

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
3. Start a fresh solo game in **Base → Host Server**. In DBAll, turn around to face the armors and press **Insert** to compare models.

| Type | Map | What to look for |
| --- | --- | --- |
| Model Test | DBAll | 109 stationary displays. Nature is ahead, with doors and lifts beyond the trees. Turn around for armor and gear. Base equipment is on the left of spawn and vehicles are on the right. |
| Deathmatch | DBNature | Five plants, four steam vents and two trees directly ahead of spawn. |

Both maps need a stock fallback for Foxtail's missing texture. If you prefer to make the ZIP by hand, take `plant.png` from your own `base\Entities.zip` and put it in a new `DBNature.zip` as the only entry, named `plant@.png` at the root. This uses Bindweed's texture until Foxtail's own model loads. Keep this ZIP local.

## Build the plugin

Use Visual Studio 2022 with Desktop development with C++, MSVC v143 and the Windows SDK. From a Developer PowerShell prompt, run

```powershell
git clone --recurse-submodules https://github.com/shadohT1/DiscoBoogie.git
Set-Location DiscoBoogie
msbuild T1OpenGLMods.sln /m /p:Configuration=Release /p:Platform=x86
```

For an existing checkout, run `git submodule update --init --recursive` before building. The solution's x86 target maps to Win32. The output is `Release\T1OpenGLMods.dll`. No model, game or HUD files are required to compile it.

To package a release, run `python tools/package_release.py v0.1.0-beta.4` with the desired tag. This creates separate plugin and FieldHUD kit ZIPs under `Release`. The packager uses an explicit file list and leaves existing version folders alone.

## Tools

These Blender scripts make the files for the eight weapons from their remakes, which aren't in this repository. The mortar needs its picture painted first, which takes a few minutes.

```
blender -b --factory-startup --python-exit-code 3 --python tools/mortar_bake.py -- <folder of the remakes> <out folder>
blender -b --factory-startup --python-exit-code 3 --python tools/weapons_glb.py -- <folder of the remakes> <out folder> mortargun chaingun disc
```
