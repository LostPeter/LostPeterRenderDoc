#!/usr/bin/env python3
"""Run this environment's GUI or renderdoccmd with independent runtime paths."""
import json
import subprocess
import sys
from workspace import configure_environment

build, app, variables = configure_environment()
args = sys.argv[1:]
if args == ["--print-environment"]:
    print(json.dumps({"build": str(build), "app": str(app), "environment": variables}, indent=2))
    raise SystemExit(0)
mode = args.pop(0) if args and args[0] in ["--gui", "--cli"] else "--cli"
if mode == "--gui":
    if not app.is_dir():
        raise SystemExit("Build this environment with ./build-renderdoc-macos.sh first")
    command = ["/usr/bin/open", "-n"]
    for key, value in variables.items():
        command.extend(["--env", f"{key}={value}"])
    command.extend([str(app), "--args", *args])
else:
    command = [str(build / "bin/renderdoccmd"), *args]
raise SystemExit(subprocess.call(command))
