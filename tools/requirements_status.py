#!/usr/bin/env python3
"""Regenerate the linked requirements dashboard from stable requirement blocks."""

import argparse
import re
from pathlib import Path


def render(root):
    directory = root / "requirements"
    current = (directory / "STATUS.md").read_text(encoding="utf-8")
    header = current.split("| ID | status | changed | verify | task |", 1)[0]
    plan = (root / "plans/gpt_plan.md").read_text(encoding="utf-8")
    tasks = {}
    for line_number, line in enumerate(plan.splitlines(), 1):
        if re.match(r"^#{1,6} ", line):
            match = re.search(r"\bGP-\d{2}\b", line)
            if match:
                tasks.setdefault(match[0], line_number)

    def link_tokens(value):
        # Already linked references remain unchanged, including explicit anchors.
        parts = re.split(r"(\[[^\]]+\]\([^)]+\))", value)
        for i in range(0, len(parts), 2):
            def replace(match):
                token = match[0]
                if token.startswith("GS-"):
                    return f"[{token}](LEGACY-REFERENCES.md#{token.lower()})"
                if token in tasks:
                    return f"[{token}](../plans/gpt_plan.md#L{tasks[token]})"
                return token
            parts[i] = re.sub(r"\b(?:GS|GP)-\d{2}\b", replace, parts[i])
        return "".join(parts).replace("|", r"\|")

    entries = {}
    for file in sorted(directory.glob("*/*.md")):
        if file.name not in ("functional.md", "technical.md"):
            continue
        text = file.read_text(encoding="utf-8")
        headings = list(re.finditer(r"^### ([A-Z]+-[FT]-\d{3})[^\n]*$", text, re.M))
        for index, heading in enumerate(headings):
            identifier = heading[1]
            if identifier in entries:
                raise ValueError(f"Duplicate requirement: {identifier}")
            end = headings[index + 1].start() if index + 1 < len(headings) else len(text)
            body = text[heading.start():end]
            status = re.search(r"status: (implemented|planned|blocked|deprecated)\]", heading[0])
            changed = re.search(r"\*\*Changed:\*\* ([^\n]+)", body)
            verify = re.search(r"^- \*\*Verify:\*\* ([^\n]+)", body, re.M)
            task = re.search(r"^- \*\*Task:\*\* ([^\n]+)", body, re.M)
            if not all((status, changed, verify, task)):
                raise ValueError(f"Incomplete metadata: {identifier}")
            line_number = text.count("\n", 0, heading.start()) + 1
            target = file.relative_to(directory).as_posix()
            entries[identifier] = (
                f"| [{identifier}]({target}#L{line_number}) | {status[1]} | "
                f"{changed[1]} | {link_tokens(verify[1])} | {link_tokens(task[1])} |\n"
            )
    return (header + "| ID | status | changed | verify | task |\n"
            "| --- | --- | --- | --- | --- |\n"
            + "".join(entries[identifier] for identifier in sorted(entries)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="fail if the dashboard is stale")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    target = root / "requirements/STATUS.md"
    result = render(root)
    if args.check:
        if target.read_text(encoding="utf-8") != result:
            parser.exit(1, "Requirements status index is stale; run tools/requirements_status.py\n")
        print("Requirements status index is current.")
    else:
        target.write_text(result, encoding="utf-8")
        print("Regenerated requirements/STATUS.md with requirement and legacy links.")


if __name__ == "__main__":
    main()
