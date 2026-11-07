"""Select only this checkout's build, configuration and Vulkan layer."""
import json
import os
import platform
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def build_directory():
    path = Path(os.environ.get("RENDERDOC_BUILD_DIR", str(ROOT / "build" / f"macos-{os.environ.get('RENDERDOC_ARCH', platform.machine())}-make-release"))).resolve()
    if ROOT / "build" not in path.parents:
        raise RuntimeError("RENDERDOC_BUILD_DIR must be inside this environment's build directory")
    return path


def configure_environment():
    identity = json.loads((ROOT / "environment.json").read_text())
    build = build_directory()
    app = build / "bin/qrenderdoc.app"
    manifest = app / "Contents/plugins/MoltenVK/MoltenVK_icd.json"
    variables = {
        "RENDERDOC_CONFIG_DIR": str(ROOT / "runtime/config"),
        "RENDERDOC_TEMP": str(ROOT / "runtime/tmp"),
        "RENDERDOC_WORKSPACE_NAME": identity["name"],
        "XDG_DATA_HOME": str(ROOT / "runtime/share"),
        "VK_IMPLICIT_LAYER_PATH": str(ROOT / "runtime/share/vulkan/implicit_layer.d"),
        "VK_DRIVER_FILES": str(manifest),
        "VK_ICD_FILENAMES": str(manifest),
    }
    for folder in ["runtime/config", "runtime/tmp", "runtime/captures", "runtime/share/vulkan/implicit_layer.d"]:
        (ROOT / folder).mkdir(parents=True, exist_ok=True)
    os.environ.update(variables)
    return build, app, variables
