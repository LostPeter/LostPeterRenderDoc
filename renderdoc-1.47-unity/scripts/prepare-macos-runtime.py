#!/usr/bin/env python3
"""Stage the Vulkan loader and MoltenVK where RenderDoc's Apple loader expects them."""
import argparse
import json
from pathlib import Path
import plistlib
import shutil
import stat


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("build_dir", type=Path)
parser.add_argument("molten_vk_prefix", type=Path)
parser.add_argument("vulkan_loader_prefix", type=Path)
args = parser.parse_args()


def copy_runtime_file(source, destination):
    # Homebrew libraries are read-only; a previous staged copy preserves that mode.
    if destination.exists():
        destination.chmod(destination.stat().st_mode | stat.S_IWUSR)
    shutil.copy2(source, destination)


manifest = json.loads((args.molten_vk_prefix / "etc/vulkan/icd.d/MoltenVK_icd.json").read_text())
manifest["ICD"]["library_path"] = "./libMoltenVK.dylib"
destinations = [args.build_dir / "plugins/MoltenVK"]
app_contents = args.build_dir / "bin/qrenderdoc.app/Contents"
if app_contents.is_dir():
    destinations.append(app_contents / "plugins/MoltenVK")
for destination in destinations:
    destination.mkdir(parents=True, exist_ok=True)
    copy_runtime_file(args.molten_vk_prefix / "lib/libMoltenVK.dylib", destination / "libMoltenVK.dylib")
    copy_runtime_file(args.vulkan_loader_prefix / "lib/libvulkan.1.dylib", destination / "libvulkan.1.dylib")
    copy_runtime_file(args.molten_vk_prefix / "LICENSE", destination / "LICENSE.MoltenVK")
    loader_license = args.vulkan_loader_prefix / "LICENSE.txt"
    if loader_license.is_file():
        copy_runtime_file(loader_license, destination / "LICENSE.Vulkan-Loader.txt")
    (destination / "MoltenVK_icd.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Vulkan runtime: {destination}")

# An existing qmake build may retain its earlier Info.plist when deployment flags change.
plist_path = app_contents / "Info.plist"
if plist_path.is_file():
    for line in (args.build_dir / "CMakeCache.txt").read_text().splitlines():
        if line.startswith("CMAKE_OSX_DEPLOYMENT_TARGET:STRING="):
            info = plistlib.loads(plist_path.read_bytes())
            info["LSMinimumSystemVersion"] = line.split("=", 1)[1]
            plist_path.write_bytes(plistlib.dumps(info))
            break

# Give each local app an independent LaunchServices identity and Vulkan layer path.
workspace_root = Path(__file__).resolve().parents[1]
identity = json.loads((workspace_root / "environment.json").read_text())
profile_root = workspace_root
if "metal-internal" in args.build_dir.name:
    profile_root = args.build_dir
    identity["bundle_id"] += ".metal-internal"
    identity["name"] = identity.get("debug_name", "RenderDoc Unity Native Metal")
if plist_path.is_file():
    info = plistlib.loads(plist_path.read_bytes())
    info["CFBundleIdentifier"] = identity["bundle_id"]
    info["CFBundleName"] = identity["name"]
    info["CFBundleDisplayName"] = identity["name"]
    # LaunchServices also applies this profile when the .app is opened directly.
    info["LSEnvironment"] = {
        "RENDERDOC_CONFIG_DIR": str(profile_root / "runtime/config"),
        "RENDERDOC_TEMP": str(profile_root / "runtime/tmp"),
        "RENDERDOC_WORKSPACE_NAME": identity["name"],
        "XDG_DATA_HOME": str(profile_root / "runtime/share"),
        "VK_IMPLICIT_LAYER_PATH": str(profile_root / "runtime/share/vulkan/implicit_layer.d"),
        "VK_DRIVER_FILES": str((app_contents / "plugins/MoltenVK/MoltenVK_icd.json").resolve()),
        "VK_ICD_FILENAMES": str((app_contents / "plugins/MoltenVK/MoltenVK_icd.json").resolve()),
    }
    plist_path.write_bytes(plistlib.dumps(info))
    core_library = app_contents / "lib/librenderdoc.dylib"
    core_library.parent.mkdir(parents=True, exist_ok=True)
    copy_runtime_file(args.build_dir / "lib/librenderdoc.dylib", core_library)

layer_text = (workspace_root / "renderdoc-1.47/renderdoc/driver/vulkan/renderdoc.json").read_text()
for key, value in {
    "VULKAN_LAYER_NAME": "VK_LAYER_RENDERDOC_Capture",
    "VULKAN_LAYER_MODULE_PATH": str((app_contents / "lib/librenderdoc.dylib").resolve()),
    "VULKAN_ENABLE_VAR": "ENABLE_VULKAN_RENDERDOC_CAPTURE",
    "RENDERDOC_VERSION_MAJOR": "1",
    "RENDERDOC_VERSION_MINOR": "47",
}.items():
    layer_text = layer_text.replace("@" + key + "@", value)
layer_manifest = json.loads(layer_text)
if "@" in json.dumps(layer_manifest):
    raise RuntimeError("Unresolved variable in local Vulkan capture layer manifest")
layer_path = profile_root / "runtime/share/vulkan/implicit_layer.d/renderdoc_capture.json"
layer_path.parent.mkdir(parents=True, exist_ok=True)
layer_path.write_text(json.dumps(layer_manifest, indent=2) + "\n")
print(f"Private Vulkan capture layer: {layer_path}")
