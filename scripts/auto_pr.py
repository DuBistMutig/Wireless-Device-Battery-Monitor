# Applies the pid-add edit for a device request: driver table entry, test vector and README row.
# Pure standard library; the workflow does the git and GitHub calls. Usage:
#   python3 scripts/auto_pr.py --body-file body.txt --issue 123 --target sonix --fixes 123,456
# Prints JSON: branch, title, body, commit_message, files.
import argparse
import json
import pathlib
import re

from device_request import load_pid_targets, matches_target, parse, parse_device_name


def read_source(path):
    return path.read_bytes().decode("utf-8", errors="replace")


def write_source(path, text):
    path.write_bytes(text.encode("utf-8"))


def sanitize_name(name, vendor_id, product_id):
    name = re.sub(r"\s+", " ", name).strip()
    name = name.replace("`", "").replace("|", "/").replace("*/", "")
    name = "".join(character for character in name if 32 <= ord(character) < 127)
    name = name[:60].strip()
    return name or f"Device {vendor_id}:{product_id}"


def find_block_close(source, opening_index):
    depth = 0
    for index in range(opening_index, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return index
    raise ValueError("unclosed block")


def insert_driver_entry(source, target, vendor_id, product_id, name, issue_number):
    pattern = re.compile(
        r"const\s+\w+\s+" + re.escape(target["driver_table"]) + r"\[\]\s*=\s*\{"
    )
    match = pattern.search(source)
    if not match:
        raise ValueError(f"table {target['driver_table']} not found")
    opening_index = source.index("{", match.start())
    closing_index = find_block_close(source, opening_index)
    if f"0x{vendor_id}, 0x{product_id}" in source[opening_index:closing_index]:
        return source
    line_start = source.rfind("\n", 0, closing_index) + 1
    entry = (
        f"    {{ 0x{vendor_id}, 0x{product_id}, {target['driver_interface']} }},"
        f"  // {name} (issue #{issue_number}, hardware untested)\n"
    )
    return source[:line_start] + entry + source[line_start:]


def insert_test_entry(source, target, vendor_id, product_id, name, issue_number):
    if f"0x{vendor_id}, 0x{product_id}" in source:
        return source
    marker = target["test_list_marker"]
    marker_index = source.find(marker)
    if marker_index < 0:
        raise ValueError(f"test marker {marker!r} not found")
    opening_index = source.index("{", marker_index)
    closing_index = find_block_close(source, opening_index)
    before = source[:closing_index].rstrip()
    if not before.endswith("}"):
        raise ValueError("the test list does not end with an entry")
    line_start = before.rfind("\n") + 1
    indent = re.match(r"[ \t]*", before[line_start:]).group(0)
    entry = (
        f",\n{indent}{{0x{vendor_id}, 0x{product_id}}},"
        f" // {name} (issue #{issue_number})\n{indent}}}"
    )
    updated = before + entry + source[closing_index + 1:]
    return re.sub(
        r"(\d+)( receiver IDs)",
        lambda match: f"{int(match.group(1)) + 1}{match.group(2)}",
        updated,
        count=1,
    )


def insert_readme_entry(source, target, vendor_id, product_id, name):
    lines = source.splitlines(keepends=True)
    for index, line in enumerate(lines):
        if not line.startswith(target["readme_row_prefix"]):
            continue
        if f"{vendor_id}:{product_id}" in line:
            return source
        marker = target["readme_insert_before"]
        position = line.find(marker)
        if position < 0:
            raise ValueError(f"README marker {marker!r} not found")
        entry = f"{name} on the `{vendor_id}:{product_id}` dongle (untested); "
        lines[index] = line[:position] + entry + line[position:]
        return "".join(lines)
    raise ValueError(f"README row {target['readme_row_prefix']!r} not found")


def build_pr_body(fix_lines, name, vendor_id, product_id, target):
    layout = target["layout"]
    display_name = target.get("display_name", target["driver_table"])
    return f"""{chr(10).join(fix_lines)}

Adds {name} (`{vendor_id}:{product_id}`) to the {display_name} driver.

### What

The issue's dump shows a `{layout["page"]}:{layout["usage"]}` collection with {layout["input_length"]}-byte input and {layout["output_length"]}-byte output reports - the protocol already handled by the existing driver. This PR only adds one entry to the `{target["driver_table"]}` table. The read-only query, echo matching and timeouts are unchanged.

### Testing

- Not tested on hardware; marked "untested" in the code and README.
- Rationale: the exact VID/PID and collection signature from the issue's dump.
- A test vector is added to `{target["test_file"]}`.

### Checklist

- [x] Read-only query
- [x] Exact VID/PID + vendor collection match
- [x] Timeouts unchanged
- [x] Device table in README updated
- [x] Test vector added
- [x] No AI co-author lines
"""


parser = argparse.ArgumentParser()
parser.add_argument("--body-file", required=True)
parser.add_argument("--issue", type=int, required=True)
parser.add_argument("--target", required=True)
parser.add_argument("--fixes", default="")
parser.add_argument("--repo-root", default=".")
arguments = parser.parse_args()

root = pathlib.Path(arguments.repo_root)
body = pathlib.Path(arguments.body_file).read_text(errors="replace")
vendor_id, product_id, collections = parse(body)
if not vendor_id:
    raise SystemExit("no VID:PID in the issue body")
target = load_pid_targets(root).get(arguments.target)
if not target:
    raise SystemExit(f"unknown target {arguments.target!r}")
if not matches_target(target, collections):
    raise SystemExit("the issue's HID layout does not match the target")

name = sanitize_name(parse_device_name(body), vendor_id, product_id)
issue_numbers = [number.strip() for number in arguments.fixes.split(",") if number.strip()]
if str(arguments.issue) not in issue_numbers:
    issue_numbers.append(str(arguments.issue))
fix_lines = [f"Fixes #{number}" for number in issue_numbers]

driver_path = root / target["driver_file"]
test_path = root / target["test_file"]
readme_path = root / target["readme_file"]
write_source(
    driver_path,
    insert_driver_entry(
        read_source(driver_path), target, vendor_id, product_id, name, arguments.issue
    ),
)
write_source(
    test_path,
    insert_test_entry(
        read_source(test_path), target, vendor_id, product_id, name, arguments.issue
    ),
)
write_source(
    readme_path,
    insert_readme_entry(
        read_source(readme_path), target, vendor_id, product_id, name
    ),
)

print(json.dumps({
    "branch": f"device/{vendor_id.lower()}-{product_id.lower()}",
    "title": f"{target['driver_file']}: Add {name} ({vendor_id}:{product_id})",
    "body": build_pr_body(fix_lines, name, vendor_id, product_id, target),
    "commit_message": f"{target['driver_file']}: Add {name} ({vendor_id}:{product_id})",
    "files": [target["driver_file"], target["test_file"], target["readme_file"]],
}, indent=1))
