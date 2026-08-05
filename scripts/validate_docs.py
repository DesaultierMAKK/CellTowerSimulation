#!/usr/bin/env python3

"""Validate release-document structure and local Markdown targets."""

from __future__ import annotations

import re
import sys
import xml.etree.ElementTree as element_tree
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
README = ROOT / "README.md"
MARKDOWN_LINK = re.compile(r"!?\[[^]]*\]\(([^)]+)\)")


def fail(message: str) -> None:
    print(f"documentation validation failed: {message}", file=sys.stderr)
    raise SystemExit(1)


def validate_readme_order(text: str) -> None:
    headings = [
        "# Cellular Handover Simulator",
        "## Demo",
        "## Scope",
        "## Features",
        "## Five-minute build and run",
        "## Protocol and handover",
        "## Scenarios and outputs",
        "## Testing and quality gates",
        "## Repository structure",
        "## Design decisions",
        "## Limitations and roadmap",
        "## Contributing, security, and license",
    ]
    positions = [text.find(heading) for heading in headings]
    if any(position < 0 for position in positions):
        fail("README is missing a required release heading")
    if positions != sorted(positions):
        fail("README release headings are out of specification order")


def validate_local_links(markdown: Path) -> None:
    text = markdown.read_text(encoding="utf-8")
    for match in MARKDOWN_LINK.finditer(text):
        target = match.group(1).strip().split("#", maxsplit=1)[0]
        if not target or "://" in target or target.startswith("mailto:"):
            continue
        resolved = (markdown.parent / target).resolve()
        if not resolved.is_relative_to(ROOT) or not resolved.exists():
            fail(f"broken local link in {markdown.relative_to(ROOT)}: {target}")


def main() -> int:
    readme_text = README.read_text(encoding="utf-8")
    validate_readme_order(readme_text)
    for markdown in [README, ROOT / "CONTRIBUTING.md", ROOT / "SECURITY.md", *ROOT.glob("docs/*.md")]:
        validate_local_links(markdown)

    if "1.0.0" not in (ROOT / "include/cellsim/core/version.hpp").read_text(encoding="utf-8"):
        fail("public version is not 1.0.0")
    if ("Frames sent: 150 | Acknowledged: 150" not in readme_text or
            "Handovers attempted: 2 | Succeeded: 2" not in readme_text):
        fail("README measured demo evidence is missing")
    element_tree.parse(ROOT / "docs/images/demo-visualizer.svg")
    print("documentation links, release order, evidence, version, and SVG passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
