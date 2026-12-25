"""Build a separate runtime ZIP from an existing Working Bridges asset pack."""
import argparse
import hashlib
import logging
from pathlib import Path
import shutil
import sys
import zipfile

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "out"
MOD = "SeanB_WorkingBridges"
DLL = "FloatingPathsGuestHeight.dll"
ASSETS = ("Main.ovl", "Init.ovl", "FloatingPathsBridgeEffects.arc", "V0A32DWSCA0BH_.aux",
          "Localised/English/UnitedKingdom/Loc.ovl", "Localised/English/UnitedStates/Loc.ovl")


def payloads(ovl):
    return {name: [hashlib.sha256(bytes(buf)).hexdigest()
                   for buf in (getattr(getattr(loader, "data_entry", None), "buffer_datas", None) or ())]
            for name, loader in ovl.loaders.items()}


def repack(source, dest):
    from generated.formats.ovl import OvlFile

    def read(file):
        ovl = OvlFile()
        ovl.load_hash_table()
        ovl.load(str(file), {"game": "Jurassic World Evolution 3"})
        return ovl

    scripts = {p.name: p.read_bytes() for p in (ROOT / "lua" / source.name).glob("*.lua")}
    ovl = read(source)
    existing = {k for k in ovl.loaders if k.endswith(".lua")}
    missing = set(scripts) - existing
    # 1.0 and the initial 1.1 packages embedded the camera module in the
    # collision module. New source packs give it its own Lua entry.
    allowed_additions = {"floatingpaths.camera.lua"} if source.name == "Main.ovl" else set()
    if not scripts or existing - set(scripts) or missing - allowed_additions:
        raise ValueError(f"Incompatible Lua entries in {source}")
    expected = payloads(ovl)
    changed = bool(missing)
    for name in sorted(missing):
        path = ROOT / "lua" / source.name / name
        entry = ovl.create_file(str(path), name)
        ovl.register_loader(entry)
        expected[name] = [hashlib.sha256(scripts[name]).hexdigest()]
    for name, data in scripts.items():
        entry = ovl.loaders[name]
        if bytes(entry.data_entry.buffer_datas[0]) == data:
            continue
        entry.data_entry.update_data((data,))
        entry.update_header(data, entry.basename)
        expected[name] = [hashlib.sha256(data).hexdigest()]
        changed = True
    if changed:
        ovl.save(str(dest))
    else:
        shutil.copyfile(source, dest)
    if payloads(read(dest)) != expected:
        raise ValueError(f"Unexpected payload changes in {dest}")
    print(source.name, len(scripts), "Lua scripts verified")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("template", type=Path, help="Existing Working Bridges 1.1 mod folder")
    parser.add_argument("cobra", type=Path, help="Cobra Tools checkout containing generated/")
    args = parser.parse_args()
    sys.path.insert(0, str(args.cobra.resolve()))
    logging.success = logging.info
    logging.disable(logging.CRITICAL)
    source = args.template.resolve()
    target = OUT / MOD
    if source == target.resolve() or not (OUT / DLL).is_file():
        parser.error("Build the DLL first and use a separate template directory.")
    for name in ASSETS:
        if not (source / name).is_file():
            parser.error(f"Missing asset {name}")
    for name in ASSETS:
        dest = target / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        if name in ("Main.ovl", "Init.ovl"):
            repack(source / name, dest)
        else:
            shutil.copyfile(source / name, dest)
    shutil.copyfile(OUT / DLL, target / DLL)
    shutil.copyfile(ROOT / "Manifest.xml", target / "Manifest.xml")
    archive = OUT / (MOD + "-1.2.1.zip")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for name in (*ASSETS, DLL, "Manifest.xml"):
            z.write(target / name, MOD + "/" + name)
    with zipfile.ZipFile(archive) as z:
        expected = [MOD + "/" + name for name in (*ASSETS, DLL, "Manifest.xml")]
        if sorted(z.namelist()) != sorted(expected) or z.testzip() is not None:
            raise ValueError("Package validation failed")
    print(archive)


if __name__ == "__main__":
    main()
