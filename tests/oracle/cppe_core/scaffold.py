"""Local, explicit installation and non-overwriting project generation."""
from pathlib import Path
import json
import re
import shutil

from .catalog import FEATURES, PROBE_ROOT

SKILL_ROOT = Path(__file__).resolve().parents[3] / "skills/cpp26"


def init_project(destination: Path, name: str, features: list[str]) -> None:
    if not re.fullmatch(r"[a-z][a-z0-9_]{0,47}", name):
        raise ValueError("Name must start with a lowercase letter and contain only a-z, 0-9 and underscores (48 characters max).")
    destination = destination.resolve()
    if destination.exists() and (not destination.is_dir() or any(destination.iterdir())):
        raise ValueError(f"Destination must be empty; no files were changed: {destination}")
    template = SKILL_ROOT / "assets/starter"
    content = {}
    for source in sorted(template.rglob("*")):
        if source.is_file():
            relative = source.relative_to(template)
            content[relative] = source.read_text(encoding="utf-8").replace("cppe_demo", name)
    content[Path("cppe.toml")] = content[Path("cppe.toml")].replace(
        'required_features = []', 'required_features = [' + ', '.join(f'"{f}"' for f in features) + ']')
    feature_tests = []
    for feature in sorted(set(features)):
        content[Path(f"tests/features/{feature}.cpp")] = (PROBE_ROOT / f"{feature}.cpp").read_text(encoding="utf-8")
        target = f"{name}_feature_{feature}"
        feature_tests.extend([
            f"add_executable({target} tests/features/{feature}.cpp)",
            f"target_link_libraries({target} PRIVATE {name}_core)",
            f"add_test(NAME feature_{feature} COMMAND {target})",
        ])
        if feature == "contracts":
            ignored = target + "_ignored"
            feature_tests.extend([
                f"add_executable({ignored} tests/features/contracts.cpp)",
                f"target_link_libraries({ignored} PRIVATE {name}_core)",
                f"target_compile_options({ignored} PRIVATE -fcontract-evaluation-semantic=ignore)",
                f"add_test(NAME feature_contracts_ignored COMMAND {ignored})",
            ])
    content[Path("CMakeLists.txt")] = content[Path("CMakeLists.txt")].replace(
        "# CPPE_FEATURE_TESTS", "\n".join(feature_tests) or "# No additional required feature tests.")
    presets = json.loads(content[Path("CMakePresets.json")])
    flags = sorted({flag for feature in features for flag in FEATURES[feature][0]})
    presets["configurePresets"][0]["cacheVariables"]["CPPE_FEATURE_FLAGS"] = ";".join(flags)
    content[Path("CMakePresets.json")] = json.dumps(presets, indent=2) + "\n"
    destination.mkdir(parents=True, exist_ok=True)
    for relative, text in content.items():
        target = destination / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text, encoding="utf-8", newline="\n")


def install_skill(project: Path, agent: str) -> Path:
    project = project.resolve()
    if not project.is_dir():
        raise ValueError(f"Project directory does not exist: {project}")
    base = ".claude/skills" if agent == "claude" else ".agents/skills"
    destination = project / base / "cpp26"
    if destination.exists() or destination.is_symlink():
        raise ValueError(f"Skill already exists; inspect/remove it explicitly before reinstalling: {destination}")
    if project.is_relative_to(SKILL_ROOT):
        raise ValueError("Cannot install a skill into its own distribution tree.")
    # Resolve parents to avoid following an existing .agents/.claude symlink outside project.
    if not destination.resolve().is_relative_to(project):
        raise ValueError("Skill destination resolves outside the selected project.")
    shutil.copytree(SKILL_ROOT, destination, ignore=shutil.ignore_patterns("__pycache__", "*.pyc", "build", "gcm.cache"))
    return destination
