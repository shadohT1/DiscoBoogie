# FieldHUD setup for Tribes 1.40

The model picker works without FieldHUD. The optional [FieldHUD kit](https://github.com/shadohT1/DiscoBoogie/releases/download/v0.1.0-beta.4/DiscoBoogie-FieldHUD-v0.1.0-beta.4.zip) contains the module source and a local artwork builder. **Keep the kit outside the game.** Copy only the finished module into your config.

## What you need

- DiscoBoogie beta.4 and an existing 1.40 config with Core HUD, Team, Event and Schedule scripts and automatic module loading. xFont is optional. Keep `base\Interface.zip` available for the stock repair gun and unlimited ammo icons.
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

Update the plugin and the module together. An older plugin with this module still shows CTF and LT. An older module with this plugin behaves as before, without the panels below.

## Game modes

A Tribes server sends each kind of information at a different time. FieldHUD never asks for more, because the request would open a menu on your screen.

- **Live**: server messages, and flag and kill events from servers that send them.
- **On screen**: team and player scores arrive only while the score menu (Tab) or another server menu is open. The objective list arrives only while the Objectives screen is open.

The panels show only scores and objectives. An unknown score shows as `--`, and an unknown status is blank. The objective panel is hidden until there is an objective to list. A score that may have changed since it arrived is dimmed.

| Mode | Live | After opening a menu or Objectives | Not available to a client |
| --- | --- | --- | --- |
| Capture the Flag, LT | Flag at home, dropped with return timer, carrier, captures since you joined | Score of a match already running, flags that were already taken | Return time of a flag dropped before you joined |
| Capture and Hold | Who takes each tower | Scores, full tower list | Running score between updates |
| Defend and Destroy | Each objective destroyed | Scores, full target list | Damage to a target that still stands |
| Find and Retrieve | Flags taken, dropped with return timer, placed and returned | Scores, full flag list | Running score between updates |
| Deathmatch | Your kills, rank and the leader, if the server sends kill events | The same from the score list | Kill limit |
| Team Deathmatch | Team scores every 40 seconds, your kills as above | Your kills | Kill limit |
| Multiple Team | Flags, towers or targets per team. With more than four teams, only names and scores fit | Score of every team, up to eight | As for the goal it uses |
| Rabbit | Who has the flag, if the server sends it | | Scores and return time |
| Team Rabbit | As for Capture the Flag | Scores | Return time without flag events |
| Training | Towers and flags taken | Full objective list | Steps of the scripted lessons |

Rabbit and Team Rabbit rules are not part of the stock scripts, so their panels only rely on the flag events. Deathmatch ranks players by ratio, then kills, like the stock score list.

Without the plugin, the script HUD keeps the full CTF and LT panels. Other modes show their name beside the clock, and Deathmatch adds your kills and deaths.

Developers can check the mode detection and match state with `tools/hud_match_test.cpp`. The compile command is on its first line.

## Troubleshooting

If the editor reports missing artwork, check the folder nesting and the 12 source filenames. To disable FieldHUD, close Tribes and move the module folder outside `config\Modules`. Restore your backup if you had a previous HUD. The plugin can stay installed for model swaps.
