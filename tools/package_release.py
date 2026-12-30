"""Package a Win32 build and the optional FieldHUD sources from explicit files."""
import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]


def notices():
    sections = ["DiscoBoogie third-party library notices"]
    for name, path in [
        ("Microsoft Detours", "Detours/LICENSE.md"),
        ("Dear ImGui", "imgui/LICENSE.txt"),
        ("fast_obj", "fast_obj/LICENSE"),
        ("plog", "plog/LICENSE"),
        ("stb", "stb/LICENSE"),
    ]:
        sections.extend([name, (ROOT / path).read_text(encoding="utf-8-sig").strip()])
    for name, path, author in [
        ("fast_obj.h", "fast_obj/fast_obj.h", "2018-2021 Richard Knight"),
        ("cgltf", "cgltf/cgltf.h", "2018-2021 Johannes Kuhlmann"),
        ("jsmn", "cgltf/cgltf.h", "2010 Serge A. Zaitsev"),
    ]:
        header = (ROOT / path).read_text(encoding="utf-8")
        start = header.index("Copyright (c) " + author)
        sections.extend([name + " (MIT)", header[start:header.index("*/", start)].strip()])
    return "\n\n".join(sections) + "\n"


def package(version, dll):
    output = ROOT / "Release" / ("DiscoBoogie-" + version)
    credits = notices()
    output.mkdir(parents=True, exist_ok=False)
    with ZipFile(output / f"DiscoBoogie-Plugin-{version}.zip", "x", ZIP_DEFLATED) as plugin:
        plugin.write(dll, "plugins/T1OpenGLMods.dll")
        plugin.writestr("DiscoBoogie-Libraries.txt", credits)
        plugin.writestr("DiscoBoogie-Plugin.txt", f"""DiscoBoogie {version} for Starsiege: Tribes 1.40 and 1.41
Windows x86, OpenGL

Close Tribes. Back up your current DLL. Copy the plugins folder beside
Tribes.exe so the file is at plugins\\T1OpenGLMods.dll.
Use a plugin-enabled client with the Visual C++ x86 runtime.

Press Insert to compare replacements or inspect visible models.
The optional FieldHUD kit requires a 1.40 Core config and local artwork.
Models, maps and the kit are separate downloads.
To uninstall, close Tribes and remove this DLL or restore your backup.

Original plugin by Karan (https://github.com/karan283861)
https://github.com/shadohT1/DiscoBoogie/releases/tag/{version}
""")
    with ZipFile(output / f"DiscoBoogie-FieldHUD-{version}.zip", "x", ZIP_DEFLATED) as kit:
        kit.write(ROOT / "docs/FieldHUD.md", "FieldHUD-kit/README.md")
        for path in ["tools/fieldhud_skin.py", "config/Modules/FieldHUD/FieldHUD.acs.cs"]:
            kit.write(ROOT / path, "FieldHUD-kit/" + path)
    print(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version", help="release tag such as v0.1.0-beta.2")
    parser.add_argument("--dll", type=Path, default=ROOT / "Release/T1OpenGLMods.dll")
    args = parser.parse_args()
    if not args.dll.is_file() or not args.version or not all(c.isalnum() or c in ".-" for c in args.version):
        parser.error("Provide a release tag and a built Win32 DLL")
    package(args.version, args.dll)
