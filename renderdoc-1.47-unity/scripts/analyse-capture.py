#!/usr/bin/env python3
"""Inspect capture metadata and optionally replay it with the local RenderDoc build."""
import argparse
import json
import os
import platform
from pathlib import Path
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, nargs="?", help="Capture or image path")
    parser.add_argument("--metadata-only", action="store_true", help="Skip GPU replay")
    parser.add_argument("--log-file", type=Path, help="Keep the native RenderDoc diagnostic log")
    args = parser.parse_args()
    from workspace import configure_environment
    build_dir, _, _ = configure_environment()
    manifest = build_dir / "plugins/MoltenVK/MoltenVK_icd.json"
    if manifest.is_file():
        os.environ["VK_DRIVER_FILES"] = str(manifest)
        os.environ["VK_ICD_FILENAMES"] = str(manifest)
    if args.log_file:
        args.log_file = args.log_file.resolve()
        args.log_file.parent.mkdir(parents=True, exist_ok=True)
    sys.path.insert(0, str(build_dir / "lib"))
    import renderdoc as rd

    report = {"version": rd.GetVersionString(), "architecture": platform.machine()}
    rd.InitialiseReplay(rd.GlobalEnvironment(), [])
    if args.log_file:
        rd.SetDebugLogFile(str(args.log_file) + ".runtime")
    capture = None
    controller = None
    try:
        capture = rd.OpenCaptureFile()
        report["capture_formats"] = [item.extension for item in capture.GetCaptureFileFormats()]
        if args.capture:
            report["file"] = str(args.capture.resolve())
            result = capture.OpenFile(report["file"], "", None)
            report["open_file"] = str(result)
            if not result:
                return 1
            report["driver"] = capture.DriverName()
            report["local_replay_support"] = capture.LocalReplaySupport().name
            if not args.metadata_only:
                result, controller = capture.OpenCapture(rd.ReplayOptions(), None)
                report["open_capture"] = str(result)
                if not result:
                    return 2
                properties = controller.GetAPIProperties()
                report["pipeline"] = properties.pipelineType.name
                report["local_renderer"] = properties.localRenderer.name
                report["root_action_count"] = len(controller.GetRootActions())
                report["buffer_count"] = len(controller.GetBuffers())
                report["textures"] = [
                    {"id": str(texture.resourceId), "width": texture.width,
                     "height": texture.height, "format": texture.format.Name()}
                    for texture in controller.GetTextures()
                ]
    finally:
        if controller is not None:
            controller.Shutdown()
        if capture is not None:
            capture.Shutdown()
        # RenderDoc removes its native log during shutdown, including an override.
        native_log = None
        if args.log_file:
            active_log = Path(rd.GetLogFile())
            if active_log.is_file():
                native_log = active_log.read_bytes()
        rd.ShutdownReplay()
        if native_log is not None:
            args.log_file.write_bytes(native_log)
        print(json.dumps(report, ensure_ascii=False, indent=2), flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
