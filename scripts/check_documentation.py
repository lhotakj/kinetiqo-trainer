#!/usr/bin/env python3
"""Enforce documentation review and validate local Markdown links."""
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
CODE_PREFIXES = (
    "src/", "antplus-bridge/", "tests/", "packaging/", "docker/",
    ".github/workflows/",
)
CODE_FILES = {
    "CMakeLists.txt", "build.sh", "build.ps1", "resources.qrc",
    "version.txt",
}
DOC_FILES = ("README.md",)
DOC_PREFIXES = ("docs/", "concepts/")


def git(*args: str) -> str:
    result = subprocess.run(
        ["git", *args], cwd=ROOT, text=True, capture_output=True, check=False
    )
    if result.returncode:
        raise RuntimeError(result.stderr.strip() or "git command failed")
    return result.stdout


def changed_files(base: str, head: str) -> list[str]:
    if base and not set(base) <= {"0"}:
        # A two-dot diff works for both push before/after and PR base/head SHAs.
        output = git("diff", "--name-only", "--diff-filter=ACMRT", base, head)
    else:
        output = git("diff-tree", "--no-commit-id", "--name-only", "-r", head)
    return sorted(p for p in output.splitlines() if p)


def is_code(path: str) -> bool:
    return path in CODE_FILES or path.startswith(CODE_PREFIXES)


def is_doc(path: str) -> bool:
    return path in DOC_FILES or path.endswith(".md") and path.startswith(DOC_PREFIXES)


def markdown_files() -> list[Path]:
    result = [ROOT / "README.md"]
    for folder in ("docs", "concepts"):
        base = ROOT / folder
        if base.exists():
            result.extend(sorted(base.rglob("*.md")))
    return [p for p in result if p.is_file()]


def check_links() -> list[str]:
    errors: list[str] = []
    # Handles standard inline Markdown links and images. Reference-style links
    # are intentionally not interpreted as URLs here.
    pattern = re.compile(r"(?<!!)\[[^\]]*\]\(([^)]+)\)")
    for file in markdown_files():
        content = file.read_text(encoding="utf-8")
        for match in pattern.finditer(content):
            raw = match.group(1).strip()
            if not raw:
                continue
            target = raw.split(maxsplit=1)[0].strip("<>")
            parsed = urlsplit(target)
            if parsed.scheme or parsed.netloc or not parsed.path:
                continue
            path = unquote(parsed.path)
            candidate = (ROOT / path.lstrip("/")) if path.startswith("/") else (file.parent / path)
            if not candidate.exists():
                line = content.count("\n", 0, match.start()) + 1
                errors.append(
                    f"{file.relative_to(ROOT)}:{line}: broken local link: {target}"
                )
    return errors


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--base", default="")
    parser.add_argument("--head", default="HEAD")
    args = parser.parse_args()

    try:
        changed = changed_files(args.base, args.head)
    except RuntimeError as exc:
        print(f"ERROR: cannot determine changed files: {exc}", file=sys.stderr)
        return 2

    code_changes = [p for p in changed if is_code(p)]
    doc_changes = [p for p in changed if is_doc(p)]
    errors = check_links()

    if code_changes and not doc_changes:
        errors.append(
            "implementation files changed without a Markdown documentation update. "
            "Update README.md, docs/ or concepts/ in the same push/PR."
        )

    if errors:
        print("Documentation validation FAILED:")
        for error in errors:
            print(f" - {error}")
        return 1

    print(f"Documentation validation passed. Changed files: {len(changed)}; "
          f"implementation files: {len(code_changes)}; documentation files: {len(doc_changes)}.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
