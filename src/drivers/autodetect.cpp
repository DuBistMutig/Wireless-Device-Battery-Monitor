// Auto-detect: reads devices no vendor driver knows when one of their HID collections has exactly
// the layout of a protocol family that several vendors share. It runs after every vendor driver and
// after the standard HID battery check, so a dedicated driver or a standard battery report always
// wins, and it uses the family's battery reader from the driver that owns it (family_readers.h).
//
// Families (exact collection layout -> query):
//   Compx          FF02:0002, 17-byte in/out   -> report 08 link + battery, checksummed (kysona.cpp)
//   Raigor         FFB5:0001, 8-byte in/out    -> report B5 status page (raigor.cpp)
//   Nordic status  FFA0:0001, feature only     -> feature 05 command 15 (sprime.cpp, Ninjutso)
//   BLK            FF90:0001, 64/65-byte in/out, no feature -> report 55 command 65 (mchose_v9pro.cpp,
//                  aula_headset.cpp)
//   Airoha RACE    FF13:0001, 62-byte in/out  -> RACE get battery (endorfy.cpp, AKG, Audeze, Turtle Beach)
//   EVision        FF1C:0092, 64-byte in/out  -> report 04 type 1A battery with echoed id (endorfy.cpp,
//                  ATK, VGN, Redragon, Ajazz, AULA keyboards)
//   XIBERIA        FF90/FF82:0001, 64-byte in/out -> report 55 65 00, then 55 10 01 (headset_chips.cpp)
//   NuPhy          0001:0000, 65-byte in/out    -> report 0 55 05 00 21 01 20 (nuphy.cpp)
//   Launcher       FF0A:0001, 65-byte in/out    -> Darmoshark frame 41 00 81 01, Keychron 4K fallback
//   CBMouse        FF02:0000, 33-byte in/out    -> report 0 30 00 01, then 0 10 (aula.cpp)
//   ATK Holtek     FF10:0001, 65/65, feature 9  -> feature 0 command 82 GetConfigData (atk_bitmouse.cpp)
//   ICARUS         FFB2:0001, 64-byte in/out    -> SetOutputAndRead 06 05 (pressplay_icarus.cpp)
//   Sinowealth     FF00:0001 iface 1, feature 8 only -> feature 05 commands 80/90 (sinowealth_receiver.cpp)
//   ATK BitMouse   FF05:0001, 64-byte in/out    -> report 08 command 07 level, 0F charging (atk_bitmouse.cpp)
//   Semico         FF02:0002 iface 0, 65-byte in/out -> report 0 AA 55 CC 33 0E status (semico.cpp)
//   Telink         008C:0001, 33/33 in/out, 1001-byte feature -> feature 51 command 06 (machenike.cpp,
//                  Keychron 1K, Darmoshark)
//   YJX mouse      FF01:0010, 65-byte in/out   -> report 0 55 30 A5 frame (mchose_g3.cpp, AJAZZ AJ139,
//                  VGN Yongjiaxin)
//   DriverCore     FFFF:0000, 65-byte feature only -> feature 0 command 83 (lamzu.cpp, Glorious, WLMouse,
//                  Arbiter, Hitscan, G-Wolves; Rongyuan's FFFF:0002 is a different protocol)
// Device requests that showed these layouts on ids no driver lists: 3738:00B0 (Compx), 32C2:0018
// (Raigor), 1915:AE8C (Nordic status), 10D6:4801 and 4C4A:4155 (BLK).
//
// Every query is a read, but a device of another protocol could still take a foreign frame badly,
// so the pass is narrow on purpose:
//   * only products no driver claimed and no other entry shows (Bluetooth, a second id);
//   * only exact layouts, never "a vendor page of at least N bytes";
//   * never a product whose name says bootloader or firmware updater (autodetect_policy.h);
//   * never a product its own vendor software assigns to another protocol (kysona_not_compx.h);
//   * a product that never answered is asked less and less often, and one that answered a family is
//     asked with that family only (autodetect::Memory, kept in %LOCALAPPDATA%\WirelessBattery\autodetect.tsv).
#include "drivers.h"
#include "autodetect_policy.h"
#include "family_readers.h"
#include "headset_chips.h"
#include "kysona_not_compx.h"

#include <atomic>
#include <cstring>
#include <ctime>
#include <set>

namespace {

bool IsCompxLayout(const HidColl& c) {
    return c.page() == 0xFF02 && c.usage() == 0x0002 && c.inLen() == 17 && c.outLen() == 17;
}

bool IsRaigorLayout(const HidColl& c) {
    return c.page() == 0xFFB5 && c.usage() == 0x0001 && c.inLen() == 8 && c.outLen() == 8;
}

bool IsNordicStatusLayout(const HidColl& c) {
    return c.page() == 0xFFA0 && c.usage() == 0x0001 && c.inLen() == 0 && c.outLen() == 0 && c.featLen() >= 32;
}

bool IsBlkLayout(const HidColl& c) {
    return c.page() == 0xFF90 && c.usage() == 0x0001 && c.inLen() == c.outLen() &&
           (c.inLen() == 64 || c.inLen() == 65) && c.featLen() == 0;
}

bool IsRaceLayout(const HidColl& c) {
    return c.page() == 0xFF13 && c.usage() == 0x0001 && c.inLen() == 62 && c.outLen() == 62;
}

// The XIBERIA receiver shares FF90:0001 64/64 with the BLK headsets; BLK is tried first and rejects a
// state byte outside 2/3/4/26, so an XIBERIA reply falls through to this reader. FF82:0001 is XIBERIA only.
bool IsXiberiaLayout(const HidColl& c) {
    return (c.page() == 0xFF90 || c.page() == 0xFF82) && c.usage() == 0x0001 && c.inLen() == 64 && c.outLen() == 64;
}

bool IsNuphyLayout(const HidColl& c) {
    return c.page() == 0x0001 && c.usage() == 0x0000 && c.inLen() == 65 && c.outLen() == 65 && c.featLen() == 0;
}

bool IsLauncherLayout(const HidColl& c) {
    return c.page() == 0xFF0A && c.usage() == 0x0001 && c.inLen() == 65 && c.outLen() == 65;
}

bool IsCbmouseLayout(const HidColl& c) {
    return c.page() == 0xFF02 && c.usage() == 0x0000 && c.inLen() == 33 && c.outLen() == 33;
}

bool IsHoltekLayout(const HidColl& c) {
    return c.page() == 0xFF10 && c.usage() == 0x0001 && c.inLen() == 65 && c.outLen() == 65 && c.featLen() == 9;
}

bool IsIcarusLayout(const HidColl& c) {
    return c.page() == 0xFFB2 && c.usage() == 0x0001 && c.inLen() == 64 && c.outLen() == 64;
}

bool IsSinowealthLayout(const HidColl& c) {
    return c.iface == 1 && c.page() == 0xFF00 && c.usage() == 0x0001 && c.featLen() == 8 && c.inLen() == 0 &&
           c.outLen() == 0;
}

bool IsBitmouseLayout(const HidColl& c) {
    return c.page() == 0xFF05 && c.usage() == 0x0001 && c.inLen() == 64 && c.outLen() == 64;
}

bool IsSemicoLayout(const HidColl& c) {
    return c.iface == 0 && c.page() == 0xFF02 && c.usage() == 0x0002 && c.inLen() == 65 && c.outLen() == 65;
}

bool IsTelinkLayout(const HidColl& c) {
    return c.page() == 0x008C && c.usage() == 0x0001 && c.inLen() == 33 && c.outLen() == 33 && c.featLen() == 1001;
}

bool IsYjxLayout(const HidColl& c) {
    return c.page() == 0xFF01 && c.usage() == 0x0010 && c.inLen() == 65 && c.outLen() == 65;
}

bool IsEvisionLayout(const HidColl& c) {
    return c.page() == 0xFF1C && c.usage() == 0x0092 && c.inLen() == 64 && c.outLen() == 64;
}

bool IsDriverCoreLayout(const HidColl& c) {
    return c.page() == 0xFFFF && c.usage() == 0x0000 && c.inLen() == 0 && c.outLen() == 0 && c.featLen() == 65;
}

// Alienware and HyperX put their own protocols on the same Airoha layout (alienware.cpp, hyperx.cpp).
bool RaceIsOtherVendor(uint16_t vid, uint16_t) { return vid == 0x413C || vid == 0x03F0 || vid == 0x0951; }

bool ReadCompx(const HidColl& collection, DeviceStatus& status) {
    HidDev device;
    if (!device.Open(collection)) return false;
    std::vector<BYTE> reply;
    bool answered = false;
    if (KysonaQuery(device, 0x03, reply)) {
        answered = true;
        status.connected = reply[6] != 0;
    }
    if ((!answered || status.connected) && KysonaQuery(device, 0x04, reply)) {
        answered = true;
        status.connected = true;
        if (reply[6] <= 100) status.percent = reply[6];
        status.charging = reply[7] != 0;
        status.millivolts = (reply[8] << 8) | reply[9];
    } else if (answered && status.connected) {
        status.asleep = true;  // the receiver says online, the mouse did not answer: keep the last value
    }
    return answered;
}

bool ReadRaigor(const HidColl& collection, DeviceStatus& status) {
    HidDev device;
    int percent = -1;
    if (!device.Open(collection) || !RaigorQueryBattery(device, percent)) return false;
    status.percent = percent;
    return true;
}

bool ReadNordicStatus(const HidColl& collection, DeviceStatus& status) {
    HidDev device;
    return device.OpenFeatureOnly(collection) && NordicStatusRead(device, false, status);
}

bool ReadBlk(const HidColl& collection, DeviceStatus& status) {
    BlkReading reading = BlkQuery(collection);
    if (!reading.answered) return false;
    if (reading.off) {
        status.asleep = true;  // the dongle answered, the headset is off or asleep
    } else {
        status.percent = reading.percent;
        status.charging = reading.charging;
        status.full = reading.full;
    }
    return true;
}

bool ReadRace(const HidColl& collection, DeviceStatus& status) {
    const int level = RaceReadLevel(collection);
    if (level < 0) return false;
    status.percent = level;  // RACE carries no charging flag
    return true;
}

bool ReadXiberia(const HidColl& collection, DeviceStatus& status) {
    int percent = -1;
    bool charging = false;
    if (!XiberiaQueryBattery(collection, percent, charging)) return false;
    status.percent = percent;
    status.charging = charging;  // unknown for this protocol, never reported as on battery
    return true;
}

bool ReadNuphy(const HidColl& collection, DeviceStatus& status) {
    int percent = -1;
    bool charging = false;
    if (!NuphyQueryBattery(collection, percent, charging)) return false;
    status.percent = percent;
    status.charging = charging;
    return true;
}

bool ReadLauncher(const HidColl& collection, DeviceStatus& status) {
    int percent = -1;
    bool charging = false;
    if (!LauncherReadBattery(collection, percent, charging)) return false;
    status.percent = percent;
    status.charging = charging;
    return true;
}

bool ReadCbmouse(const HidColl& collection, DeviceStatus& status) {
    int percent = -1;
    bool charging = false;
    if (!CbmouseReadBattery(collection, percent, charging)) return false;
    status.percent = percent;
    status.charging = charging;
    return true;
}

bool ReadHoltek(const HidColl& collection, DeviceStatus& status) {
    HidDev device;
    return device.Open(collection) && HoltekQueryBattery(device, status);
}

bool ReadIcarus(const HidColl& collection, DeviceStatus& status) {
    int percent = -1;
    if (!IcarusQueryBattery(collection, percent)) return false;
    status.percent = percent;
    return true;
}

bool ReadSinowealth(const HidColl& collection, DeviceStatus& status) {
    HidDev device;
    return device.OpenFeatureOnly(collection) && SinowealthQuery(device, status);
}

bool ReadBitmouse(const HidColl& collection, DeviceStatus& status) {
    HidDev device;
    if (!device.Open(collection)) return false;
    const int level = BitmouseQuery(device, 0x07);
    if (level < 1 || level > 100) return false;
    status.percent = level;
    status.charging = BitmouseQuery(device, 0x0F) == 1;
    return true;
}

bool ReadSemico(const HidColl& collection, DeviceStatus& status) {
    HidDev device;
    return device.Open(collection) && SemicoQuery(device, status);
}

bool ReadTelink(const HidColl& collection, DeviceStatus& status) {
    return TelinkStatusRead(collection, collection.vid, status);
}

bool ReadYjx(const HidColl& collection, DeviceStatus& status) {
    int percent = -1;
    bool charging = false;
    if (!MchoseG3Query(collection, percent, charging)) return false;
    status.percent = percent;
    status.charging = charging;
    return true;
}

bool ReadEvision(const HidColl& collection, DeviceStatus& status) {
    HidDev device;
    return device.Open(collection) && EvisionReadBattery(device, status);
}

bool ReadDriverCore(const HidColl& collection, DeviceStatus& status) {
    HidDev device;
    int percent = -1;
    bool charging = false;
    if (!device.OpenFeatureOnly(collection) || !DriverCoreRead(device, percent, charging)) return false;
    status.connected = percent > 0;  // 0 = a dongle without its mouse
    if (percent > 0) status.percent = percent;
    status.charging = charging;
    return true;
}

// 3554:FA09 is the BY keyboard receiver of issue #191: never a mouse frame, not even in the relaxed
// match below (the Redragon K673 is woken by every request).
bool CompxIsOther(uint16_t vid, uint16_t pid) { return kysona::IsNotCompx(vid, pid) || (vid == 0x3554 && pid == 0xFA09); }

struct FamilySpec {
    const wchar_t* label;    // tooltip: "Auto-detected (<label> protocol)"
    const char* name;        // in the device key and in autodetect.tsv
    DeviceKind defaultKind;  // when the collections do not tell
    USHORT page, usage;      // the vendor channel, for the relaxed match
    bool strong;             // reply validation strong enough for the relaxed match
    bool (*matches)(const HidColl&);
    bool (*read)(const HidColl&, DeviceStatus&);
    bool (*vendorAssignsOther)(uint16_t, uint16_t);  // the vendor's own software names another protocol
};

// Strong families first: the relaxed match (same page and usage, other report lengths) tries them in
// this order and stops at the first validated reply.
const FamilySpec kFamilies[] = {
    { L"Compx", "compx", DeviceKind::Mouse, 0xFF02, 0x0002, true, IsCompxLayout, ReadCompx, CompxIsOther },
    { L"ATK BitMouse", "bitmouse", DeviceKind::Mouse, 0xFF05, 0x0001, true, IsBitmouseLayout, ReadBitmouse, nullptr },
    { L"Semico", "semico", DeviceKind::Keyboard, 0xFF02, 0x0002, true, IsSemicoLayout, ReadSemico, nullptr },
    { L"Telink", "telink", DeviceKind::Mouse, 0x008C, 0x0001, true, IsTelinkLayout, ReadTelink, nullptr },
    { L"Sinowealth", "sinowealth", DeviceKind::Mouse, 0xFF00, 0x0001, true, IsSinowealthLayout, ReadSinowealth, nullptr },
    { L"EVision", "evision", DeviceKind::Keyboard, 0xFF1C, 0x0092, true, IsEvisionLayout, ReadEvision, nullptr },
    { L"NuPhy", "nuphy", DeviceKind::Keyboard, 0x0001, 0x0000, true, IsNuphyLayout, ReadNuphy, nullptr },
    { L"Launcher", "launcher", DeviceKind::Mouse, 0xFF0A, 0x0001, true, IsLauncherLayout, ReadLauncher, nullptr },
    { L"ICARUS", "icarus", DeviceKind::Mouse, 0xFFB2, 0x0001, true, IsIcarusLayout, ReadIcarus, nullptr },
    { L"CBMouse", "cbmouse", DeviceKind::Mouse, 0xFF02, 0x0000, true, IsCbmouseLayout, ReadCbmouse, nullptr },
    { L"BLK", "blk", DeviceKind::Headset, 0xFF90, 0x0001, true, IsBlkLayout, ReadBlk, nullptr },
    { L"XIBERIA", "xiberia", DeviceKind::Headset, 0xFF90, 0x0001, false, IsXiberiaLayout, ReadXiberia, nullptr },
    { L"Airoha RACE", "race", DeviceKind::Headset, 0xFF13, 0x0001, true, IsRaceLayout, ReadRace, RaceIsOtherVendor },
    { L"Raigor", "raigor", DeviceKind::Mouse, 0xFFB5, 0x0001, true, IsRaigorLayout, ReadRaigor, nullptr },
    { L"DriverCore", "drivercore", DeviceKind::Mouse, 0xFFFF, 0x0000, false, IsDriverCoreLayout, ReadDriverCore, nullptr },
    { L"Nordic status", "nordic", DeviceKind::Mouse, 0xFFA0, 0x0001, false, IsNordicStatusLayout, ReadNordicStatus, nullptr },
    { L"YJX", "yjx", DeviceKind::Mouse, 0xFF01, 0x0010, false, IsYjxLayout, ReadYjx, nullptr },
    { L"ATK Holtek", "holtek", DeviceKind::Mouse, 0xFF10, 0x0001, false, IsHoltekLayout, ReadHoltek, nullptr },
};

// The relaxed match: same vendor page and usage as the family, report lengths not checked. Only for
// families with strong reply validation and only on vendor pages, so a standard keyboard or mouse
// collection never sees a vendor frame.
bool IsLooseMatch(const HidColl& c, const FamilySpec& spec) {
    return spec.strong && spec.page >= 0xFF00 && c.page() == spec.page && c.usage() == spec.usage;
}

std::wstring MemoryPath() {
    wchar_t appdata[MAX_PATH] = {};
    DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, MAX_PATH);
    if (!length || length >= MAX_PATH) return {};
    std::wstring folder = std::wstring(appdata) + L"\\WirelessBattery";
    CreateDirectoryW(folder.c_str(), nullptr);
    return folder + L"\\autodetect.tsv";
}

void LoadMemory(autodetect::Memory& memory) {
    std::wstring path = MemoryPath();
    if (path.empty()) return;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    std::string text;
    char buffer[4096];
    DWORD bytesRead = 0;
    while (ReadFile(file, buffer, sizeof(buffer), &bytesRead, nullptr) && bytesRead) text.append(buffer, bytesRead);
    CloseHandle(file);
    memory.Parse(text);
}

void SaveMemory(autodetect::Memory& memory) {
    std::wstring path = MemoryPath();
    if (path.empty()) return;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    const std::string text = memory.Serialize();
    DWORD written = 0;
    WriteFile(file, text.data(), (DWORD)text.size(), &written, nullptr);
    CloseHandle(file);
    memory.Saved();
}

std::atomic<bool> g_autoDetectEnabled{ false };

}  // namespace

// Off by default: the pass sends family queries to devices no driver knows, so the user turns it on
// in the menu ("Try to read unknown devices").
void SetAutoDetectEnabled(bool on) { g_autoDetectEnabled = on; }

void PollAutoDetect(PollContext& ctx) {
    if (!g_autoDetectEnabled) return;
    static autodetect::Memory memory;
    static bool loaded = false;
    if (!loaded) {
        LoadMemory(memory);
        loaded = true;
    }
    const uint64_t now = (uint64_t)std::time(nullptr);

    // In-memory checks first: most polls have no unclaimed product with a family layout, and then the
    // pass costs no device or container lookup at all.
    std::vector<const HidColl*> candidates;  // first collection of each such product
    std::set<std::pair<USHORT, USHORT>> seen;
    for (const auto& c : ctx.colls) {
        if (ctx.IsClaimed(c.vid, c.pid) || autodetect::NeverProbe(c.vid, c.pid) || !seen.insert({ c.vid, c.pid }).second) continue;
        for (const FamilySpec& spec : kFamilies)
            if (!ctx.Find(c.vid, c.pid, spec.matches).empty() || !ctx.Find(c.vid, c.pid, [&spec](const HidColl& coll) {
                    return IsLooseMatch(coll, spec);
                }).empty()) {
                candidates.push_back(&c);
                break;
            }
    }
    if (candidates.empty()) return;

    std::set<std::wstring> reported;  // physical devices another entry already shows
    for (const auto& c : ctx.colls)
        if (ctx.IsClaimed(c.vid, c.pid)) reported.insert(HidContainer(c.path));

    for (const HidColl* first : candidates) {
        const USHORT vid = first->vid, pid = first->pid;
        const std::wstring container = HidContainer(first->path);
        if (ctx.btContainers.count(container) || reported.count(container)) continue;
        std::wstring name;  // not every collection carries the product string
        for (const auto& other : ctx.colls)
            if (name.empty() && other.vid == vid && other.pid == pid) name = HidProduct(other);
        if (autodetect::LooksLikeBootloader(name)) continue;

        const FamilySpec* known = nullptr;  // the family this product answered before
        for (const FamilySpec& spec : kFamilies)
            if (memory.Confirmed(autodetect::Key(spec.name, vid, pid))) known = &spec;

        // Exact layout first; then the relaxed match for products whose layout differs from the family
        // (other report lengths, same vendor page and usage). A product its vendor's own software assigns
        // to another protocol is only read by the family it names, never by the relaxed match.
        const FamilySpec* used = nullptr;
        DeviceStatus status;
        const bool vendorNamesOtherProtocol = kysona::IsNotCompx(vid, pid);
        for (int pass = 0; pass < 2 && !used; pass++) {
            if (pass == 1 && vendorNamesOtherProtocol) break;
            for (const FamilySpec& spec : kFamilies) {
                if (known && known != &spec) continue;
                if (spec.vendorAssignsOther && spec.vendorAssignsOther(vid, pid)) continue;
                if (pass == 1 && !ctx.Find(vid, pid, spec.matches).empty()) continue;  // already asked exactly
                std::vector<const HidColl*> matching;
                if (pass == 0) {
                    matching = ctx.Find(vid, pid, spec.matches);
                } else {
                    matching = ctx.Find(vid, pid, [&spec](const HidColl& coll) { return IsLooseMatch(coll, spec); });
                }
                if (matching.empty()) continue;
                const std::string key = autodetect::Key(spec.name, vid, pid);
                if (!memory.ShouldTry(key, now)) continue;

                bool answered = false;
                for (const HidColl* collection : matching)
                    if ((answered = spec.read(*collection, status))) break;
                memory.Record(key, answered, now);
                if (answered) used = &spec;
                if (used) break;
            }
        }
        if (!used) continue;

        status.key = L"auto:" + std::wstring(used->name, used->name + std::strlen(used->name)) + L":" + Hex4(vid) + L":" + Hex4(pid);
        status.name = name.empty() ? L"Wireless device" : name;
        status.kind = KindFromCollections(ctx.colls, vid, pid);
        if (status.kind == DeviceKind::Other) status.kind = used->defaultKind;
        status.via = L"2.4 GHz receiver";
        status.detail = L"Auto-detected (" + std::wstring(used->label) + L" protocol)";
        status.graceSec = 1800;
        ctx.Add(status, vid, pid);
    }
    if (memory.Changed()) SaveMemory(memory);
}
