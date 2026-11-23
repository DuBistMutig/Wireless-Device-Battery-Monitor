# Classifies a device request issue: already supported, needs only a product id, matches an
# auto-detect family, or needs a capture. Pure standard library, no network; the workflow does the
# GitHub calls. Usage:
#   python3 scripts/triage_device.py --body-file body.txt [--repo-root .]
# Prints JSON: classification, labels, comment, device_key, vid, pid.
import argparse
import json
import pathlib
import re

FAMILY_SPEC = re.compile(
    r'\{\s*L"([^"]+)",\s*"([^"]+)",\s*DeviceKind::\w+,\s*(0x[0-9A-Fa-f]+),\s*(0x[0-9A-Fa-f]+),\s*(true|false),\s*(\w+)'
)
PREDICATE = re.compile(r"bool\s+(\w+)\(const HidColl& c\)\s*\{(.*?)\n\}", re.S)
LENGTH = re.compile(r"c\.(inLen|outLen|featLen)\(\)\s*==\s*(\d+)")
PAGE_USAGE = re.compile(r"c\.page\(\)\s*==\s*(0x[0-9A-Fa-f]+)\s*&&\s*c\.usage\(\)\s*==\s*(0x[0-9A-Fa-f]+)")

# Drivers that take any unclaimed product of their vendor id, so a new model needs no entry.
WILDCARD_VIDS = {
    "046D": "logitech", "1532": "razer", "1038": "steelseries", "1B1C": "corsair", "03F0": "hyperx",
    "0951": "hyperx", "0B0E": "jabra", "3434": "keychron", "24AE": "rapoo", "2DC8": "8bitdo",
    "373E": "lamzu", "37B0": "lamzu", "3554": "kysona", "373B": "kysona", "3770": "kysona",
    "33E4": "kysona", "3710": "kysona", "35BB": "kysona", "3151": "ajazz", "249A": "ajazz",
    "248A": "ajazz", "5253": "mchose", "04A5": "zowie",
}


def read_families(root):
    source = (root / "src/drivers/autodetect.cpp").read_text(errors="replace")
    predicates = {}
    for name, body in PREDICATE.findall(source):
        lengths = {field: int(value) for field, value in LENGTH.findall(body)}
        pages = PAGE_USAGE.findall(body)
        if pages:
            page, usage = (int(pages[0][0], 16), int(pages[0][1], 16))
        else:
            page = usage = None
        predicates[name] = {"lengths": lengths, "page": page, "usage": usage}
    families = []
    for label, name, page, usage, strong, predicate in FAMILY_SPEC.findall(source):
        spec = predicates.get(predicate, {"lengths": {}, "page": None, "usage": None})
        families.append({
            "label": label,
            "name": name,
            "page": spec["page"] if spec["page"] is not None else int(page, 16),
            "usage": spec["usage"] if spec["usage"] is not None else int(usage, 16),
            "strong": strong == "true",
            "lengths": spec["lengths"],
        })
    return families


def strip_comments(source):
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    return re.sub(r"//[^\n]*", "", source)


def driver_index(root):
    """Driver sources without comments, for an exact VID:PID lookup. The engine is not a driver."""
    return {
        path.name: strip_comments(path.read_text(errors="replace")).upper()
        for path in sorted((root / "src/drivers").glob("*.cpp"))
        if path.name != "autodetect.cpp"
    }


def find_pair(vid, pid, text):
    """A VID:PID is listed when the two values sit together: "3554:F5F7", 0x3554F5F7,
    `0x3554, 0xF5F7` or `0x3554, { 0xF5F7 ...`."""
    patterns = (
        f"{vid}:{pid}",
        f"0X{vid}{pid}",
        rf"0X{vid}\s*,\s*0X{pid}",
        rf"0X{vid}\s*,\s*\{{\s*0X{pid}",
    )
    return any(re.search(pattern, text) for pattern in patterns)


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


def classify(root, body):
    vid, pid, collections = parse(body)
    if not vid:
        return {"classification": "needs-info", "comment": "No VID:PID found. Copy the device info from the app again."}
    device_key = f"{vid}:{pid}"
    labels = ["device-request", f"device:{vid}-{pid}".lower()]

    files = driver_index(root)
    listed_in = [name for name, text in files.items() if find_pair(vid, pid, text)]
    if listed_in:
        return {
            "classification": "listed",
            "labels": labels + ["status:supported"],
            "device_key": device_key,
            "comment": (
                f"`{device_key}` is already in the driver source ({', '.join(sorted(listed_in)[:3])}). "
                "If it still shows no battery, the build may be older than the driver; try the latest release."
            ),
        }

    if vid in WILDCARD_VIDS:
        return {
            "classification": "wildcard",
            "labels": labels + ["status:supported"],
            "device_key": device_key,
            "comment": (
                f"The {WILDCARD_VIDS[vid]} driver scans every product of vendor id `{vid}`, so `{device_key}` "
                "should be read without an entry. If it is not, attach a `BatteryHub.exe --dump` output."
            ),
        }

    families = read_families(root)
    for family in families:
        for collection in collections:
            if collection["page"] != family["page"] or collection["usage"] != family["usage"]:
                continue
            exact = all(
                key not in family["lengths"] or family["lengths"][key] == collection[key]
                for key in ("in", "out", "feat")
            )
            if exact:
                return {
                    "classification": "family",
                    "labels": labels + ["status:auto-detected"],
                    "device_key": device_key,
                    "comment": (
                        f"`{device_key}` matches the **{family['label']}** auto-detect family "
                        "(same page, usage and report lengths), so the current build reads it without a code change. "
                        "If it does not, attach a `BatteryHub.exe --dump` output."
                    ),
                }
            if family["strong"] and family["page"] >= 0xFF00:
                return {
                    "classification": "family-relaxed",
                    "labels": labels + ["status:auto-detected"],
                    "device_key": device_key,
                    "comment": (
                        f"`{device_key}` is on the **{family['label']}** vendor channel (page/usage match, other "
                        "report lengths). The relaxed match should read it; if it does not, attach a `BatteryHub.exe --dump` output."
                    ),
                }

    return {
        "classification": "needs-capture",
        "labels": labels + ["status:needs-capture"],
        "device_key": device_key,
        "comment": (
            f"No family matches `{device_key}`. This needs one capture of the device's own app reading the battery: "
            "run Wireshark with USBPcap while the vendor app shows the level, or attach the app's traffic notes. "
            "Once the query and reply are known, this becomes a driver or a family."
        ),
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--body-file", required=True)
    parser.add_argument("--repo-root", default=".")
    arguments = parser.parse_args()
    body = pathlib.Path(arguments.body_file).read_text(errors="replace")
    result = classify(pathlib.Path(arguments.repo_root), body)
    print(json.dumps(result, indent=1))


if __name__ == "__main__":
    main()
