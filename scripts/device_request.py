# Shared parsing for device-request issues: VID:PID, HID collections, device name and pid targets.
import json
import re


def parse(body):
    pair = re.search(r"\b([0-9A-Fa-f]{4}):([0-9A-Fa-f]{4})\b", body)
    vid, pid = (pair.group(1).upper(), pair.group(2).upper()) if pair else (None, None)
    collections = []
    for match in re.finditer(r"if(-?\d+)\s+([0-9A-Fa-f]{4}):([0-9A-Fa-f]{4})\s+(\d+)/(\d+)/(\d+)", body):
        collections.append({
            "iface": int(match.group(1)),
            "page": int(match.group(2), 16),
            "usage": int(match.group(3), 16),
            "in": int(match.group(4)),
            "out": int(match.group(5)),
            "feat": int(match.group(6)),
        })
    return vid, pid, collections


def parse_device_name(body):
    match = re.search(r"^Device:\s*(.+)$", body, re.MULTILINE)
    return match.group(1).strip() if match else ""


def load_pid_targets(root):
    path = root / "scripts/pid_targets.json"
    if not path.exists():
        return {}
    return json.loads(path.read_text(errors="replace"))


def matches_target(target, collections):
    layout = target["layout"]
    page = int(layout["page"], 16)
    usage = int(layout["usage"], 16)
    for collection in collections:
        if collection["page"] != page or collection["usage"] != usage:
            continue
        if collection["in"] != layout["input_length"]:
            continue
        if collection["out"] != layout["output_length"]:
            continue
        if collection["feat"] != layout["feature_length"]:
            continue
        return True
    return False
