"""Small lexical policy checker. This is deliberately not a C++ semantic analyzer."""
from dataclasses import asdict, dataclass
from fnmatch import fnmatchcase
from pathlib import Path
import re
import tomllib

SUFFIXES = {".cpp", ".cppm", ".cc", ".cxx", ".ixx", ".h", ".hpp", ".hxx", ".hh"}
HEADERS = {".h", ".hpp", ".hxx", ".hh"}
IGNORED = {".git", ".venv", "__pycache__", "gcm.cache", "build", "vendor", "third_party"}
LITERALS = re.compile(
    r'(?P<raw>(?:u8|u|U|L)?R"(?P<delimiter>[^ ()\\\t\r\n]{0,16})\([\s\S]*?\)(?P=delimiter)")'
    r'|(?P<comment>//[^\n]*|/\*[\s\S]*?\*/)'
    r'|(?P<string>(?:u8|u|U|L)?"(?:\\[\s\S]|[^"\\])*")'
    r"|(?P<char>(?<![\w'])(?:u8|u|U|L)?'(?:\\[\s\S]|[^'\\\n])*')"
)


@dataclass(frozen=True)
class Finding:
    path: str
    line: int
    rule: str
    severity: str
    message: str


def sanitize(source: str) -> tuple[str, list[int]]:
    # Translation phase 2 splices lines even inside // comments.
    chars, lines = [], []
    line, index = 1, 0
    while index < len(source):
        if source[index] == "\\" and source[index + 1:index + 2] in {"\n", "\r"}:
            end = index + (3 if source[index + 1:index + 3] == "\r\n" else 2)
            index = end
            line += 1
            continue
        char = source[index]
        chars.append(char)
        lines.append(line)
        line += char == "\n"
        index += 1
    text = "".join(chars)
    text = LITERALS.sub(lambda m: "".join("\n" if c == "\n" else " " for c in m.group()), text)
    return text, lines


def check_source(path: str, source: str, allow_preprocessor: bool = False) -> list[Finding]:
    code, lines = sanitize(source.lstrip("\ufeff"))
    findings = []

    def add(position, rule, severity, message):
        findings.append(Finding(path, lines[position] if position < len(lines) else 1, rule, severity, message))

    if Path(path).suffix.lower() in HEADERS and not allow_preprocessor:
        add(0, "CPPE002", "error", "Use a named module interface (.cppm) instead of a project header.")
    if not allow_preprocessor:
        for match in re.finditer(r"(?m)^[ \t]*(?:#|%:)", code):
            add(match.start(), "CPPE001", "error", "Preprocessor directive in application code; use modules/constexpr or an explicit platform boundary.")
    checks = [
        (r"\busing\s+namespace\s+std\s*;", "CPPE003", "warning", "Keep std names qualified, especially in module interfaces."),
        (r"\b(?:new|delete|malloc|calloc|realloc|free)\b", "CPPE004", "warning", "Review manual allocation/ownership; prefer values, containers and RAII. Placement new may be intentional."),
        (r"\bstd\s*::\s*endl\b", "CPPE005", "warning", "Use a newline unless flushing on every write is required."),
        (r"\breinterpret_cast\s*<", "CPPE006", "warning", "Review representation, alignment and lifetime; isolate low-level boundaries."),
        (r"\b(?:export\s+)?import\s*<", "CPPE007", "error", "Use import std or a named module; this CMake profile does not support header units."),
        (r"\bint\s+main\s*\(", "CPPE010", "warning", "Use the project convention auto main(...) -> int; int remains the required result type."),
        (r"\breturn\s+std\s*::\s*move\s*\(\s*[A-Za-z_]\w*\s*\)\s*;", "CPPE011", "warning", "Review return std::move(name): a returned local normally benefits from elision/implicit move; do not rewrite intentional transfers blindly."),
        (r"\bNULL\b", "CPPE012", "warning", "Use nullptr for a null pointer value in new C++ code."),
        (r"\bstd\s*::\s*enable_if(?:_t)?\b", "CPPE013", "warning", "Prefer an appropriate standard concept/requires clause for new C++26 interfaces; preserve necessary legacy interoperation."),
    ]
    for pattern, rule, severity, message in checks:
        for match in re.finditer(pattern, code):
            if rule == "CPPE004" and match.group() == "delete" and code[:match.start()].rstrip().endswith("="):
                continue  # A deleted special member/function is not a delete-expression.
            add(match.start(), rule, severity, message)
    for start in re.finditer(r"\btemplate\s*<", code):
        depth, end = 1, start.end()
        while end < len(code) and depth:
            depth += (code[end] == "<") - (code[end] == ">")
            end += 1
        if depth:
            continue
        parameters = code[start.end():end - 1]
        for match in re.finditer(r"\b(?:typename|class)\s*(?:\.\.\.\s*)?([A-Za-z_]\w*)", parameters):
            name = match.group(1)
            if re.fullmatch(r"[A-Za-z](?:s|\d+)?", name):
                add(start.end() + match.start(1), "CPPE009", "warning",
                    f"Name template parameter '{name}' by its role, such as Element, Range, Enum or ValueTypes.")
    if Path(path).suffix.lower() in {".cppm", ".ixx"} and not re.search(r"\bexport\s+module\s+[a-zA-Z_]", code):
        add(0, "CPPE008", "error", "Module interface must declare export module <name> (including interface partitions).")
    return sorted(findings, key=lambda f: (f.line, f.rule))


def lint(root: Path) -> dict:
    root = root.resolve()
    if not root.is_dir():
        raise ValueError(f"Project directory does not exist: {root}")
    config_path = root / "cppe.toml"
    config = tomllib.loads(config_path.read_text(encoding="utf-8")) if config_path.exists() else {}
    patterns = config.get("policy", {}).get("allow_preprocessor", [])
    if not isinstance(patterns, list) or not all(isinstance(p, str) for p in patterns):
        raise ValueError("policy.allow_preprocessor must be an array of relative glob strings")
    roots = config.get("scan", {}).get("roots", ["."])
    if not isinstance(roots, list) or not roots or not all(isinstance(p, str) for p in roots):
        raise ValueError("scan.roots must be a nonempty array of relative directory strings")
    files = set()
    for value in roots:
        folder = (root / value).resolve()
        if not folder.is_relative_to(root) or not folder.is_dir():
            raise ValueError(f"Scan directory must exist inside the project: {value}")
        for file in folder.rglob("*"):
            relative = file.relative_to(root)
            if (file.suffix.lower() in SUFFIXES and file.is_file()
                    and not any(p in IGNORED for p in relative.parts)
                    and file.resolve().is_relative_to(root)):
                files.add(file)
    findings, boundaries = [], []
    for file in sorted(files):
        path = file.relative_to(root).as_posix()
        allowed = any(fnmatchcase(path, p) for p in patterns)
        if allowed:
            boundaries.append(path)
        findings.extend(check_source(path, file.read_text(encoding="utf-8-sig"), allowed))
    return {"schema_version": 1, "files_scanned": len(files), "boundaries": boundaries,
            "findings": [asdict(f) for f in findings],
            "ok": bool(files) and not any(f.severity == "error" for f in findings)}
