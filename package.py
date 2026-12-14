"""Package the compiled Windows mod for the Spore ModAPI Easy Installer."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
from native_dialogue import build_dialogue_package

root = Path(__file__).resolve().parent
build = root / "build"
mod = build / "LivingPlanet.sporemod"
dialogue = build / "LivingPlanetDialogue.package"
build_dialogue_package(dialogue, root / "assets" / "universe-wheel-preview.png")
with ZipFile(mod.with_suffix(".tmp"), "w", compression=ZIP_DEFLATED) as archive:
    archive.write(root / "ModInfo.xml", "ModInfo.xml")
    archive.write(build / "LivingPlanet.dll", "LivingPlanet.dll")
    archive.write(dialogue, dialogue.name)
mod.with_suffix(".tmp").replace(mod)
print(mod)

