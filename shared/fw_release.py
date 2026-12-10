# PlatformIO-Post-Build-Skript (alle Projekte): legt nach jedem Build die aktuelle Firmware mit
# Versionsanhang im Repo-Ordner firmware/ ab, z. B. firmware/Entfeuchter-2.0.0.bin. Dieser Ordner
# IST im Repo (anders als Aeroponik/firmware/, das lokale Archiv mit allen Versionen + .elf) --
# der pre-commit-Hook nimmt ihn bei jedem Commit mit. Pro Projekt liegt dort nur die aktuelle
# Version; aeltere Dateien desselben Projekts werden beim Build entfernt (bleiben in der Git-Historie).
#
# Version: #define FW_VERSION "x.y.z" oder FW_VERSION_MAJOR/_MINOR/_PATCH irgendwo in src/.
# Ohne Version heisst die Datei nur <Projekt>.bin.
#
# Schutz: Enthaelt die Firmware einen Text aus src/local_config.h (private Voreinstellungen wie
# IP-Adressen, die per .gitignore nicht ins oeffentliche Repo sollen), wird sie NICHT abgelegt.
#
# Einbinden in platformio.ini:  extra_scripts = post:../shared/fw_release.py
import glob
import os
import re
import shutil

Import("env")

PROJECT_DIR = env.subst("$PROJECT_DIR")
PROJECT = os.path.basename(os.path.normpath(PROJECT_DIR))
OUT_DIR = os.path.join(os.path.dirname(os.path.normpath(PROJECT_DIR)), "firmware")


def read_sources():
    texts = []
    for pattern in ("src/**/*.h", "src/**/*.cpp", "src/**/*.ino", "include/**/*.h"):
        for path in glob.glob(os.path.join(PROJECT_DIR, pattern), recursive=True):
            if os.path.basename(path) == "local_config.h":
                continue
            try:
                with open(path, encoding="utf-8", errors="replace") as f:
                    texts.append(f.read())
            except OSError:
                pass
    return "\n".join(texts)


def read_version():
    src = read_sources()
    m = re.search(r'#define\s+FW_VERSION\s+"([^"]+)"', src)
    if m:
        return m.group(1)
    parts = [re.search(r"#define\s+FW_VERSION_%s\s+(\d+)" % k, src) for k in ("MAJOR", "MINOR", "PATCH")]
    if parts[0] and parts[1]:
        return ".".join(p.group(1) for p in parts if p)
    return None


def private_strings():
    path = os.path.join(PROJECT_DIR, "src", "local_config.h")
    if not os.path.exists(path):
        return []
    with open(path, encoding="utf-8", errors="replace") as f:
        text = re.sub(r"//.*", "", f.read())   # auskommentierte Zeilen zaehlen nicht
    return [s for s in re.findall(r'"([^"]{4,})"', text)]


def release(target, source, env):
    build_dir = env.subst("$BUILD_DIR")
    progname = env.subst("$PROGNAME")
    files = [os.path.join(build_dir, progname + ext) for ext in (".bin", ".uf2")]
    files = [f for f in files if os.path.exists(f)]
    if not files:
        print("fw_release: keine firmware.bin/.uf2 gefunden")
        return

    secrets = private_strings()
    for f in files:
        with open(f, "rb") as fh:
            data = fh.read()
        for s in secrets:
            if s.encode("utf-8") in data:
                print("fw_release: NICHT abgelegt -- %s enthaelt einen Text aus src/local_config.h "
                      "(private Voreinstellung). Fuer das Repo ohne local_config.h bauen." % os.path.basename(f))
                return

    version = read_version()
    base = PROJECT + ("-" + version if version else "")
    os.makedirs(OUT_DIR, exist_ok=True)
    keep = set()
    for f in files:
        name = base + os.path.splitext(f)[1]
        shutil.copyfile(f, os.path.join(OUT_DIR, name))
        keep.add(name)
        print("fw_release: firmware/" + name)
    # aeltere Versionen desselben Projekts entfernen (nur Dateien dieses Projekts!)
    for old in glob.glob(os.path.join(OUT_DIR, PROJECT + "*")):
        name = os.path.basename(old)
        own = name == PROJECT + os.path.splitext(name)[1] or name.startswith(PROJECT + "-")
        if own and name not in keep and os.path.splitext(name)[1] in (".bin", ".uf2"):
            os.remove(old)
            print("fw_release: entfernt firmware/" + name)
    if not version:
        print("fw_release: keine FW_VERSION gefunden -- Datei ohne Versionsanhang")


# An die Dateien selbst gehaengt (nicht an "buildprog"): so laeuft es bei jedem Build, der die
# Firmware neu erzeugt -- auch bei "Upload". RP2040: die .uf2 entsteht nach der .bin, daher beide.
env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", release)
env.AddPostAction("$BUILD_DIR/${PROGNAME}.uf2", release)
