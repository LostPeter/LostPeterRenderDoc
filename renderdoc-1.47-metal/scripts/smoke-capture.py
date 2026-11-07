#!/usr/bin/env python3
"""Launch one explicitly selected local sample, capture a frame, and stop that test process."""
import argparse
import json
import os
from pathlib import Path
import signal
import sys
import tempfile
import time
from workspace import ROOT, configure_environment

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("application", type=Path)
parser.add_argument("--cwd", type=Path, required=True)
parser.add_argument("--api", required=True, choices=["Vulkan", "OpenGL", "Metal"])
parser.add_argument("--report", type=Path, required=True)
args = parser.parse_args()
build, _, variables = configure_environment()
# Python bindings inject build/lib; its private test manifest must name exactly that dylib.
# GUI manifests continue to point at Contents/lib and are never rewritten by this check.
layer_dir = Path(tempfile.mkdtemp(prefix="smoke-layers-", dir=Path(variables["RENDERDOC_TEMP"])))
manifest = json.loads((Path(variables["VK_IMPLICIT_LAYER_PATH"]) / "renderdoc_capture.json").read_text())
manifest["layer"]["library_path"] = str(build / "lib/librenderdoc.dylib")
(layer_dir / "renderdoc_capture.json").write_text(json.dumps(manifest, indent=2))
os.environ["VK_IMPLICIT_LAYER_PATH"] = str(layer_dir)
sys.path.insert(0, str(build / "lib"))
import renderdoc as rd

report = {"workspace": str(ROOT), "application": str(args.application), "expected_api": args.api,
          "injected_library": str(build / "lib/librenderdoc.dylib"), "test_layer_manifest": str(layer_dir / "renderdoc_capture.json")}
control = None
pid = 0
started = False
native_log = None
success = False
rd.InitialiseReplay(rd.GlobalEnvironment(), [])
log_path = args.report.resolve().with_suffix(".native.log")
log_path.parent.mkdir(parents=True, exist_ok=True)
rd.SetDebugLogFile(str(log_path) + ".runtime")
try:
    capture_prefix = ROOT / "runtime/captures" / ("smoke-" + args.api.lower() + "-" + str(time.time_ns()))
    result = rd.ExecuteAndInject(str(args.application.resolve()), str(args.cwd.resolve()), "", [],
                                 str(capture_prefix), rd.CaptureOptions(), False)
    report["launch_result"] = str(result.result)
    report["ident"] = result.ident
    if not result.result or not result.ident:
        raise RuntimeError("ExecuteAndInject did not establish a target")
    control = rd.CreateTargetControl("", result.ident, "isolated-workspace-smoke", False)
    if not control:
        raise RuntimeError("Could not connect to launched target")
    pid = control.GetPID()
    report["pid"] = pid
    deadline = time.monotonic() + 90
    while time.monotonic() < deadline and control.Connected():
        message = control.ReceiveMessage(None)
        if message.type == rd.TargetControlMessageType.RegisterAPI:
            api = message.apiUse
            report["api_status"] = {"name": api.name, "supported": api.supported, "presenting": api.presenting,
                                    "message": api.supportMessage}
            if api.name == args.api and api.supported and api.presenting and not started:
                control.TriggerCapture(1)
                started = True
        elif message.type == rd.TargetControlMessageType.NewCapture:
            capture = message.newCapture
            report["capture"] = {"path": capture.path, "frame": capture.frameNumber,
                                  "api": capture.api, "bytes": capture.byteSize}
            success = Path(capture.path).is_file() and capture.byteSize > 0
            break
        time.sleep(0.05)
    if not success:
        raise RuntimeError("No complete capture received before timeout")
except Exception as error:
    report["error"] = str(error)
finally:
    if control:
        control.Shutdown()
    if pid:
        try:
            os.kill(pid, signal.SIGTERM)
            report["test_process_stopped"] = True
        except ProcessLookupError:
            report["test_process_already_exited"] = True
    active_log = Path(rd.GetLogFile())
    if active_log.is_file():
        native_log = active_log.read_bytes()
    rd.ShutdownReplay()
    if native_log is not None:
        log_path.write_bytes(native_log)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n")
    print(json.dumps(report, ensure_ascii=False, indent=2), flush=True)
raise SystemExit(0 if success else 1)
