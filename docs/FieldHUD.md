# FieldHUD setup for Tribes 1.40

The model picker works without FieldHUD. The optional [FieldHUD kit](https://github.com/shadohT1/DiscoBoogie/releases/download/v0.1.0-beta.2/DiscoBoogie-FieldHUD-v0.1.0-beta.2.zip) contains the module source and a local artwork builder. **Keep the kit outside the game.** Copy only the finished module into your config.

## What you need

- DiscoBoogie beta.2 and an existing 1.40 config with Core HUD, Team, Event and Schedule scripts and automatic module loading. xFont is optional. Keep `base\Interface.zip` available for the stock repair gun and unlimited ammo icons.
- Windows with Bahnschrift, Python 3 and Pillow.
- A folder containing your own inventory icons. The Minimalist WeaponHUD layout uses these names and dimensions.

| Size | PNG files |
| --- | --- |
| 64 × 32 | `disc.png`, `chaingun.png`, `grenade.png`, `plasma.png`, `sniper.png`, `blaster.png`, `elf.png`, `mortar.png`, `target.png` |
| 26 × 26 | `repkit.png`, `beacon.png`, `gren.png` |

The kit excludes game files, inventory art, fonts and personal settings. The icons remain the same when you change a model.

## Build and install

1. Extract the kit to a work folder and open PowerShell in the directory containing `tools` and `config`. A source checkout works too.
2. Replace the example icon path below with your own folder. Choose an output folder that does not exist.

```powershell
python -m pip install Pillow
python tools/fieldhud_skin.py "D:\MyIcons\WeaponHUD" ".\FieldHUD"
```

3. Check that the new `FieldHUD` folder contains `FieldHUD.acs.cs` and 54 PNGs. Close Tribes. Back up any existing `config\Modules\FieldHUD` and `config\FieldHUD.ini`, then copy the new folder into `config\Modules`. The script should be at `config\Modules\FieldHUD\FieldHUD.acs.cs`.
4. Start a match, press **Insert** and select **HUD Editor**. Use **Save layout** to keep your edits. See the [editor controls](https://github.com/shadohT1/DiscoBoogie#editing-fieldhud).

If the editor reports missing artwork, check the folder nesting and the 12 source filenames. To disable FieldHUD, close Tribes and move the module folder outside `config\Modules`. Restore your backup if you had a previous HUD. The plugin can stay installed for model swaps.
