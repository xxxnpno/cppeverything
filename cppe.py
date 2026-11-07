"""Repository entry point; the distributable implementation lives inside the skill."""
from pathlib import Path
import runpy

if __name__ == "__main__":
    runpy.run_path(str(Path(__file__).parent / "skills/cpp26/scripts/cppe.py"), run_name="__main__")
