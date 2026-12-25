"""Searchable, source-backed recipes shared by the CLI, probes and project generator."""
import json
from pathlib import Path

SKILL_ROOT = Path(__file__).resolve().parents[3] / "skills/cpp26"
PROBE_ROOT = SKILL_ROOT / "assets/probes"
CATALOG_PATH = SKILL_ROOT / "references/features.json"


def load_catalog(document: dict) -> dict[str, dict]:
    result = {}
    for entry in document["features"]:
        name = entry["id"]
        if name in result:
            raise ValueError(f"Duplicate feature identifier: {name}")
        source = PROBE_ROOT / entry["recipe"]
        if not source.resolve().is_relative_to(PROBE_ROOT.resolve()) or not source.is_file():
            raise ValueError(f"Missing or invalid feature recipe: {name}")
        result[name] = entry
    return result


_DOCUMENT = json.loads(CATALOG_PATH.read_text(encoding="utf-8"))
CATALOG = load_catalog(_DOCUMENT)
FEATURES = {name: (entry["flags"], (PROBE_ROOT / entry["recipe"]).read_text(encoding="utf-8"))
            for name, entry in CATALOG.items()}


def search_features(query: str = "", include_source: bool = False) -> dict:
    terms = query.lower().split()
    matches = []
    for name, entry in CATALOG.items():
        searchable = " ".join([name, entry["title"], entry["use_when"], *entry["keywords"]]).lower()
        if all(term in searchable for term in terms):
            item = dict(entry, recipe_path=str(PROBE_ROOT / entry["recipe"]))
            if include_source:
                item["source"] = FEATURES[name][1]
            matches.append(item)
    return {"schema_version": 1, "research_date": _DOCUMENT["research_date"], "features": matches,
            "note": "Catalog entries describe exact recipes. Only compiler probes establish availability."}
