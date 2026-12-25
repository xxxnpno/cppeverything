"""Verification as an inspectable result, including failed and skipped stages."""
from datetime import datetime, timezone
import json
from pathlib import Path
import time
import tomllib
import xml.etree.ElementTree as ET

from .catalog import FEATURES
from .lint import lint
from .probes import doctor
from .process import run


def verify(root: Path, compiler: str = "g++", build_type: str = "Debug", *,
           sanitize: bool = False, build_dir: Path | None = None, timeout: int = 300,
           log=None) -> dict:
    root = root.resolve()
    if not root.is_dir():
        raise ValueError(f"Project directory does not exist: {root}")
    suffix = build_type.lower() + ("-sanitize" if sanitize else "")
    build = build_dir.resolve() if build_dir else root / "build" / suffix
    report = {"schema_version": 1, "kind": "verification", "project": str(root),
              "timestamp_utc": datetime.now(timezone.utc).isoformat(), "build_dir": str(build),
              "build_type": build_type, "sanitize": sanitize, "ok": False,
              "exit_code": 1, "stages": [], "capabilities": None}
    started = time.monotonic()
    names = ["source-policy", "capabilities", "build-profile", "configure", "build", "test"]

    def stage(name, ok, details):
        report["stages"].append({"name": name, "status": "passed" if ok else "failed", "details": details})
        if log:
            log(f"{name}: {'PASS' if ok else 'FAIL'}")
            if isinstance(details, dict) and details.get("output"):
                log(details["output"])

    def finish():
        seen = {step["name"] for step in report["stages"]}
        report["stages"].extend({"name": name, "status": "skipped", "details": {}}
                                for name in names if name not in seen)
        report["seconds"] = round(time.monotonic() - started, 3)
        build.mkdir(parents=True, exist_ok=True)
        (build / "verification.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        return report

    policy = lint(root)
    stage("source-policy", policy["ok"] and not policy["findings"], policy)
    if not report["stages"][-1]["status"] == "passed":
        return finish()
    config_path = root / "cppe.toml"
    config = tomllib.loads(config_path.read_text(encoding="utf-8")) if config_path.exists() else {}
    required = config.get("toolchain", {}).get("required_features", [])
    if not isinstance(required, list) or any(not isinstance(f, str) or f not in FEATURES for f in required):
        raise ValueError("toolchain.required_features must contain known feature names; see features")
    try:
        probe = doctor(compiler, required, timeout, full=False)
    except (ValueError, OSError) as error:
        stage("capabilities", False, {"error": str(error)})
        report["exit_code"] = 2
        return finish()
    report["capabilities"] = probe
    stage("capabilities", probe["ok"], {"required": probe["required"], "scope": probe["scope"]})
    build.mkdir(parents=True, exist_ok=True)
    (build / "capabilities.json").write_text(json.dumps(probe, indent=2) + "\n", encoding="utf-8")
    if not probe["ok"]:
        return finish()
    flags = probe["profile_flags"]
    profile = {key: probe[key] for key in ("compiler", "identity", "version", "target", "artifacts")}
    profile.update(flags=flags, sanitize=sanitize, build_type=build_type, source=str(root))
    profile_path = build / "cppe-profile.json"
    if profile_path.exists() and json.loads(profile_path.read_text(encoding="utf-8")) != profile:
        stage("build-profile", False, {"error": "Compiler/flags/artifacts changed. Choose a fresh --build-dir."})
        return finish()
    profile_path.write_text(json.dumps(profile, indent=2) + "\n", encoding="utf-8")
    stage("build-profile", True, profile)
    commands = [
        ("configure", ["cmake", "-S", str(root), "-B", str(build), "-G", "Ninja",
         f"-DCMAKE_CXX_COMPILER={probe['compiler']}", f"-DCMAKE_BUILD_TYPE={build_type}",
         "-DCPPE_FEATURE_FLAGS=" + ";".join(flags), "-DCPPE_SANITIZE=" + ("ON" if sanitize else "OFF")]),
        ("build", ["cmake", "--build", str(build), "--parallel", "2"]),
        ("test", ["ctest", "--test-dir", str(build), "--output-on-failure", "--no-tests=error", "--output-junit", str(build / "ctest.xml")]),
    ]
    for name, command in commands:
        step = run(command, root, timeout)
        stage(name, step["returncode"] == 0, step)
        if name == "test" and (build / "ctest.xml").is_file():
            suite = ET.parse(build / "ctest.xml").getroot()
            report["tests"] = {key: int(suite.get(key, "0")) for key in ("tests", "failures", "errors", "skipped")}
        if step["returncode"]:
            if step.get("launch_error"):
                report["exit_code"] = 2
            return finish()
    report.update(ok=True, exit_code=0)
    return finish()
