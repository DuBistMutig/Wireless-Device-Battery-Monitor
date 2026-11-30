// Exercise the auto-detect pass without hardware: the family readers are stubbed, the layout
// matching, the safety rules and the back-off are the production code.
#include "../src/drivers/autodetect_policy.h"
#include "../src/drivers/drivers.h"
#include "../src/drivers/family_readers.h"

#include <cassert>
#include <cstdio>
#include <map>

static int compxQueries, raigorQueries, nordicQueries, blkQueries, raceQueries, driverCoreQueries, evisionQueries, bitmouseQueries, semicoQueries, telinkQueries, yjxQueries, sinowealthQueries, icarusQueries, cbmouseQueries, holtekQueries, launcherQueries, nuphyQueries, xiberiaQueries;
static bool deviceAnswers = true;
static BlkReading blkReply;
static std::map<std::wstring, std::wstring> productNames;  // HID path -> product string

bool HidDev::Open(const HidColl& collection) { c_ = collection; return true; }
bool HidDev::OpenFeatureOnly(const HidColl& collection) { c_ = collection; return true; }
void HidDev::Close() {}
std::wstring HidProduct(const HidColl& collection) {
    auto found = productNames.find(collection.path);
    return found == productNames.end() ? L"" : found->second;
}
std::wstring Hex4(USHORT value) { wchar_t buffer[5]; swprintf(buffer, 5, L"%04X", value); return buffer; }
DeviceKind KindFromCollections(const std::vector<HidColl>&, USHORT, USHORT) { return DeviceKind::Other; }
// Test paths look like "device#collection"; the part before '#' is the physical device.
std::wstring HidContainer(const std::wstring& path) { return L"container:" + path.substr(0, path.find(L'#')); }

bool KysonaQuery(HidDev&, BYTE command, std::vector<BYTE>& reply) {
    compxQueries++;
    if (!deviceAnswers) return false;
    reply.assign(17, 0);
    reply[0] = 0x08;
    reply[1] = command;
    reply[6] = command == 0x03 ? 1 : 64;  // 03: mouse linked; 04: 64%
    reply[8] = 0x0F;
    reply[9] = 0xA0;  // 4000 mV
    return true;
}
bool RaigorQueryBattery(HidDev&, int& percent) {
    raigorQueries++;
    if (!deviceAnswers) return false;
    percent = 55;
    return true;
}
bool NordicStatusRead(HidDev&, bool, DeviceStatus& status) {
    nordicQueries++;
    if (!deviceAnswers) return false;
    status.connected = true;
    status.percent = 80;
    return true;
}
bool DriverCoreRead(HidDev&, int& percent, bool& charging) {
    driverCoreQueries++;
    if (!deviceAnswers) return false;
    percent = 91;
    charging = true;
    return true;
}
bool XiberiaQueryBattery(const HidColl&, int& percent, bool& charging) {
    xiberiaQueries++;
    if (!deviceAnswers) return false;
    percent = 61;
    charging = false;
    return true;
}
bool NuphyQueryBattery(const HidColl&, int& percent, bool& charging) {
    nuphyQueries++;
    if (!deviceAnswers) return false;
    percent = 66;
    charging = false;
    return true;
}
bool LauncherReadBattery(const HidColl&, int& percent, bool& charging) {
    launcherQueries++;
    if (!deviceAnswers) return false;
    percent = 53;
    charging = true;
    return true;
}
bool CbmouseReadBattery(const HidColl&, int& percent, bool& charging) {
    cbmouseQueries++;
    if (!deviceAnswers) return false;
    percent = 68;
    charging = false;
    return true;
}
bool HoltekQueryBattery(HidDev&, DeviceStatus& status) {
    holtekQueries++;
    if (!deviceAnswers) return false;
    status.percent = 71;
    return true;
}
bool IcarusQueryBattery(const HidColl&, int& percent) {
    icarusQueries++;
    if (!deviceAnswers) return false;
    percent = 82;
    return true;
}
bool SinowealthQuery(HidDev&, DeviceStatus& status) {
    sinowealthQueries++;
    if (!deviceAnswers) return false;
    status.percent = 76;
    return true;
}
int BitmouseQuery(HidDev&, BYTE command) {
    bitmouseQueries++;
    if (!deviceAnswers) return -1;
    return command == 0x07 ? 63 : 1;  // level, then charging flag
}
bool SemicoQuery(HidDev&, DeviceStatus& status) {
    semicoQueries++;
    if (!deviceAnswers) return false;
    status.connected = true;
    status.percent = 44;
    return true;
}
bool TelinkStatusRead(const HidColl&, USHORT, DeviceStatus& status) {
    telinkQueries++;
    if (!deviceAnswers) return false;
    status.percent = 58;
    return true;
}
bool MchoseG3Query(const HidColl&, int& percent, bool& charging) {
    yjxQueries++;
    if (!deviceAnswers) return false;
    percent = 39;
    charging = true;
    return true;
}
bool EvisionReadBattery(HidDev&, DeviceStatus& status) {
    evisionQueries++;
    if (!deviceAnswers) return false;
    status.percent = 47;
    return true;
}
int RaceReadLevel(const HidColl&) {
    raceQueries++;
    return deviceAnswers ? 72 : -1;
}
BlkReading BlkQuery(const HidColl&) {
    blkQueries++;
    BlkReading reading = blkReply;
    if (!deviceAnswers) reading.answered = false;
    return reading;
}

static HidColl Collection(USHORT vid, USHORT pid, const wchar_t* path, USHORT page, USHORT usage,
                          USHORT inLength, USHORT outLength, USHORT featureLength) {
    HidColl collection;
    collection.vid = vid;
    collection.pid = pid;
    collection.path = path;
    collection.caps.UsagePage = page;
    collection.caps.Usage = usage;
    collection.caps.InputReportByteLength = inLength;
    collection.caps.OutputReportByteLength = outLength;
    collection.caps.FeatureReportByteLength = featureLength;
    return collection;
}

static int Queries() { return compxQueries + raigorQueries + nordicQueries + blkQueries + raceQueries + driverCoreQueries + evisionQueries + bitmouseQueries + semicoQueries + telinkQueries +
               yjxQueries + sinowealthQueries + icarusQueries + cbmouseQueries + holtekQueries + launcherQueries + nuphyQueries + xiberiaQueries; }

static PollContext Poll(std::vector<HidColl> collections) {
    PollContext ctx;
    ctx.colls = collections;
    PollAutoDetect(ctx);
    return ctx;
}

int main() {
    // Off by default: nothing is probed until the user turns it on.
    {
        PollContext off;
        PollAutoDetect(off);
        assert(off.out.empty());
    }
    // Devices known to misbehave on a foreign frame are never probed.
    assert(autodetect::NeverProbe(0x0ECB, 0x20D9) && !autodetect::NeverProbe(0x10D6, 0x4801));
    assert(autodetect::NeverProbe(0x03F0, 0x0D93) && autodetect::NeverProbe(0x054C, 0x0CE6));
    assert(!autodetect::NeverProbe(0x3738, 0x00B0) && !autodetect::NeverProbe(0x03F0, 0x0C9D));
    SetAutoDetectEnabled(true);
    // The pass keeps its memory in %LOCALAPPDATA%\WirelessBattery: use a fresh folder, never the real one.
    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    const std::wstring sandbox = std::wstring(temp) + L"autodetect_test_" + std::to_wstring(GetTickCount64());
    CreateDirectoryW(sandbox.c_str(), nullptr);
    SetEnvironmentVariableW(L"LOCALAPPDATA", sandbox.c_str());

    // Policy: names that mean bootloader / updater, and words that only contain the letters.
    assert(autodetect::LooksLikeBootloader(L"Nordic DFU Bootloader"));
    assert(autodetect::LooksLikeBootloader(L"Firmware Upgrade Device"));
    assert(autodetect::LooksLikeBootloader(L"USB ISP"));
    assert(!autodetect::LooksLikeBootloader(L"VGN Flash Extreme"));
    assert(!autodetect::LooksLikeBootloader(L"Display Dongle"));
    assert(!autodetect::LooksLikeBootloader(L"Toyota Wireless Mouse"));
    assert(autodetect::Memory::DelayAfterMisses(2) == 0);
    assert(autodetect::Memory::DelayAfterMisses(3) == 5 * 60);
    assert(autodetect::Memory::DelayAfterMisses(6) == 40 * 60);
    assert(autodetect::Memory::DelayAfterMisses(9) == 60 * 60);
    {   // Memory: survives a save and load; a known device changes nothing, so nothing is rewritten.
        autodetect::Memory memory;
        const std::string known = autodetect::Key("compx", 0x3738, 0x00B0), silent = autodetect::Key("blk", 0x0D8C, 0x036F);
        assert(known == "compx:3738:00B0");
        memory.Record(known, true, 1000);
        for (int poll = 0; poll < 3; poll++) memory.Record(silent, false, 1000);
        autodetect::Memory loaded;
        loaded.Parse(memory.Serialize());
        assert(loaded.Confirmed(known) && !loaded.Confirmed(silent));
        assert(!loaded.ShouldTry(silent, 1000 + 299) && loaded.ShouldTry(silent, 1000 + 300));
        loaded.Record(known, true, 2000);
        loaded.Record(known, false, 2000);
        assert(!loaded.Changed() && loaded.ShouldTry(known, 2000));
        autodetect::Memory broken;
        broken.Parse("garbage\n\ncompx:1111:2222\tx\n");
        assert(broken.Serialize().empty());
    }

    {   // Compx layout on an id no driver lists (LIV Wireless request): read and tagged.
        productNames[L"liv#col01"] = L"LIV Wireless";
        auto ctx = Poll({ Collection(0x3738, 0x00B0, L"liv#col01", 0xFF02, 0x0002, 17, 17, 0) });
        assert(ctx.out.size() == 1);
        const DeviceStatus& status = ctx.out[0];
        assert(status.key == L"auto:compx:3738:00B0" && status.name == L"LIV Wireless");
        assert(status.percent == 64 && status.millivolts == 4000 && status.connected && !status.asleep);
        assert(status.kind == DeviceKind::Mouse && status.detail == L"Auto-detected (Compx protocol)");
        assert(ctx.IsClaimed(0x3738, 0x00B0));
    }
    {   // The vendor's own software assigns the id to another protocol: no frame at all.
        int before = Queries();
        auto ctx = Poll({ Collection(0x373B, 0x1216, L"nk#col01", 0xFF02, 0x0002, 17, 17, 0) });
        assert(ctx.out.empty() && Queries() == before);
    }
    {   // Claimed by a vendor driver: left alone.
        int before = Queries();
        PollContext ctx;
        ctx.colls = { Collection(0x3554, 0xF58A, L"r1#col01", 0xFF02, 0x0002, 17, 17, 0) };
        ctx.Claim(0x3554, 0xF58A);
        PollAutoDetect(ctx);
        assert(ctx.out.empty() && Queries() == before);
    }
    {   // A bootloader with a family layout: no frame.
        productNames[L"boot#col01"] = L"Nordic DFU Bootloader";
        int before = Queries();
        auto ctx = Poll({ Collection(0x1915, 0xAC0B, L"boot#col01", 0xFFA0, 0x0001, 0, 0, 74) });
        assert(ctx.out.empty() && Queries() == before);
    }
    {   // The 20-byte BY keyboard receiver of issue #191 (3554:FA09): never a frame, even in the
        // relaxed match.
        int before = Queries();
        auto ctx = Poll({ Collection(0x3554, 0xFA09, L"by#col01", 0xFF02, 0x0002, 20, 20, 0) });
        assert(ctx.out.empty() && Queries() == before);
    }
    {   // Relaxed match: same vendor page and usage as Compx, other report lengths, unlisted id.
        auto ctx = Poll({ Collection(0x1234, 0x5678, L"loose#col01", 0xFF02, 0x0002, 20, 20, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:compx:1234:5678");
    }
    {   // Nordic status layout (Ninjutso Sora V2 8K request): feature-only collection read.
        auto ctx = Poll({ Collection(0x1915, 0xAE8C, L"sora#col02", 0xFFA0, 0x0001, 0, 0, 74) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:nordic:1915:AE8C" && ctx.out[0].percent == 80);
        assert(ctx.out[0].name == L"Wireless device");
    }
    {   // A product that never answers: asked on three polls, then it waits.
        deviceAnswers = false;
        HidColl raigor = Collection(0x32C2, 0x0018, L"rx#col03", 0xFFB5, 0x0001, 8, 8, 0);
        int before = raigorQueries;
        for (int poll = 0; poll < 3; poll++) assert(Poll({ raigor }).out.empty());
        assert(raigorQueries == before + 3);
        assert(Poll({ raigor }).out.empty() && raigorQueries == before + 3);
        deviceAnswers = true;
    }
    {   // A product that answered once keeps being asked while it is silent.
        HidColl raigor = Collection(0x1EA8, 0x0001, L"known#col01", 0xFFB5, 0x0001, 8, 8, 0);
        assert(Poll({ raigor }).out.size() == 1);
        deviceAnswers = false;
        int before = raigorQueries;
        for (int poll = 0; poll < 5; poll++) Poll({ raigor });
        assert(raigorQueries == before + 5);
        deviceAnswers = true;
    }
    {   // BLK headset dongle with the headset off: listed asleep, as a headset.
        blkReply.answered = true;
        blkReply.off = true;
        auto ctx = Poll({ Collection(0x10D6, 0x4801, L"g06#col03", 0xFF90, 0x0001, 64, 64, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].asleep && ctx.out[0].percent == -1);
        assert(ctx.out[0].kind == DeviceKind::Headset && ctx.out[0].key == L"auto:blk:10D6:4801");
    }
    {   // Already shown through Bluetooth: left alone.
        int before = Queries();
        PollContext ctx;
        ctx.colls = { Collection(0x4C4A, 0x4156, L"bt#col01", 0xFF90, 0x0001, 64, 64, 0) };
        ctx.btContainers.insert(L"container:bt");
        PollAutoDetect(ctx);
        assert(ctx.out.empty() && Queries() == before);
    }
    {   // Same physical device as a claimed id (a second interface): left alone.
        int before = Queries();
        PollContext ctx;
        ctx.colls = { Collection(0x046D, 0x0AF7, L"combo#col01", 0xFF00, 0x0001, 20, 20, 0),
                      Collection(0x4C4A, 0x4157, L"combo#col02", 0xFF90, 0x0001, 64, 64, 0) };
        ctx.Claim(0x046D, 0x0AF7);
        PollAutoDetect(ctx);
        assert(ctx.out.empty() && Queries() == before);
    }
    {   // Stock Airoha dongle layout: RACE battery, listed as a headset.
        auto ctx = Poll({ Collection(0x34F0, 0x5310, L"plyr#col04", 0xFF13, 0x0001, 62, 62, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:race:34F0:5310" && ctx.out[0].percent == 72);
        assert(ctx.out[0].kind == DeviceKind::Headset && ctx.out[0].detail == L"Auto-detected (Airoha RACE protocol)");
    }
    {   // DriverCore receiver no driver lists (WLMOUSE HUAN 8K request): feature-only read.
        auto ctx = Poll({ Collection(0x36A7, 0xA863, L"huan#col03", 0xFFFF, 0x0000, 0, 0, 65) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:drivercore:36A7:A863");
        assert(ctx.out[0].percent == 91 && ctx.out[0].charging && ctx.out[0].connected);
    }
    {   // XIBERIA on FF82 (BLK only claims FF90): headset entry.
        auto ctx = Poll({ Collection(0x36F9, 0x0002, L"k06s#col04", 0xFF82, 0x0001, 64, 64, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:xiberia:36F9:0002" && ctx.out[0].percent == 61);
        assert(ctx.out[0].kind == DeviceKind::Headset);
    }
    {   // NuPhy layout on interface 3 (Kick75 IO dongle 19F5:2620): listed as a keyboard.
        auto ctx = Poll({ Collection(0x19F5, 0x2620, L"kick#col03", 0x0001, 0x0000, 65, 65, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:nuphy:19F5:2620" && ctx.out[0].percent == 66);
        assert(ctx.out[0].kind == DeviceKind::Keyboard);
    }
    {   // Launcher FF0A layout: Darmoshark/Keychron protocol.
        auto ctx = Poll({ Collection(0x1915, 0x0723, L"m3s#col04", 0xFF0A, 0x0001, 65, 65, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:launcher:1915:0723");
        assert(ctx.out[0].percent == 53 && ctx.out[0].charging);
    }
    {   // CBMouse 33-byte frame: AULA SC580 layout.
        auto ctx = Poll({ Collection(0x088D, 0x062E, L"sc580#col02", 0xFF02, 0x0000, 33, 33, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:cbmouse:088D:062E" && ctx.out[0].percent == 68);
    }
    {   // ATK Holtek GetConfigData layout: 65/65 with a 9-byte feature report.
        auto ctx = Poll({ Collection(0x373B, 0x1178, L"nano8k#col01", 0xFF10, 0x0001, 65, 65, 9) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:holtek:373B:1178" && ctx.out[0].percent == 71);
    }
    {   // ICARUS FFB2 layout: 64-byte reports, level from the 06 05 reply.
        auto ctx = Poll({ Collection(0x7768, 0x6434, L"icarus#col01", 0xFFB2, 0x0001, 64, 64, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:icarus:7768:6434" && ctx.out[0].percent == 82);
    }
    {   // Sinowealth receiver: feature-only 8-byte collection.
        HidColl receiver = Collection(0x258A, 0x002F, L"sw#col02", 0xFF00, 0x0001, 0, 0, 8);
        receiver.iface = 1;
        auto ctx = Poll({ receiver });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:sinowealth:258A:002F" && ctx.out[0].percent == 76);
    }
    {   // ATK NK mouse NANO dongle layout: level and charging from the BITMOUSE commands.
        auto ctx = Poll({ Collection(0x373B, 0x1216, L"nk#col05", 0xFF05, 0x0001, 64, 64, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:bitmouse:373B:1216");
        assert(ctx.out[0].percent == 63 && ctx.out[0].charging);
    }
    {   // Semico status on interface 0: read and listed.
        HidColl semico = Collection(0x1A2C, 0x0001, L"x98#col01", 0xFF02, 0x0002, 65, 65, 0);
        semico.iface = 0;
        auto ctx = Poll({ semico });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:semico:1A2C:0001" && ctx.out[0].percent == 44);
    }
    {   // The same 65/65 layout on interface 3 is DARKRIM's CRC protocol: no Semico frame. The id is one
        // the Compx relaxed match already excludes, so no family probes it.
        HidColl darkrim = Collection(0x33E4, 0x5808, L"dark#col03", 0xFF02, 0x0002, 65, 65, 0);
        darkrim.iface = 3;
        int before = Queries();
        auto ctx = Poll({ darkrim });
        assert(ctx.out.empty() && Queries() == before);
    }
    {   // Telink status collection: Keychron 1K layout, listed as a mouse.
        auto ctx = Poll({ Collection(0x3434, 0xD030, L"kbd#col02", 0x008C, 0x0001, 33, 33, 1001) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:telink:3434:D030" && ctx.out[0].percent == 58);
        assert(ctx.out[0].kind == DeviceKind::Mouse);
    }
    {   // YJX 55 30 A5 frame: MCHOSE G3 layout.
        auto ctx = Poll({ Collection(0x3837, 0x418C, L"g3#col02", 0xFF01, 0x0010, 65, 65, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:yjx:3837:418C");
        assert(ctx.out[0].percent == 39 && ctx.out[0].charging);
    }
    {   // The VGN N87 keyboard shares page and usage but has 240-byte reports: no mouse frame.
        int before = Queries();
        auto ctx = Poll({ Collection(0xA8A5, 0x2255, L"n87#col10", 0xFF01, 0x0010, 16, 240, 0) });
        assert(ctx.out.empty() && Queries() == before);
    }
    {   // EVision keyboard receiver no driver lists: listed as a keyboard.
        auto ctx = Poll({ Collection(0x320F, 0x5099, L"kb#col02", 0xFF1C, 0x0092, 64, 64, 0) });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:evision:320F:5099");
        assert(ctx.out[0].percent == 47 && ctx.out[0].kind == DeviceKind::Keyboard);
    }
    {   // Rongyuan's FFFF:0002 is another protocol: no DriverCore frame.
        int before = Queries();
        auto ctx = Poll({ Collection(0x3151, 0x4011, L"ry#col02", 0xFFFF, 0x0002, 0, 0, 65) });
        assert(ctx.out.empty() && Queries() == before);
    }
    {   // HyperX on the same layout speaks its own protocol: no RACE frame.
        int before = raceQueries;
        auto ctx = Poll({ Collection(0x03F0, 0x0FCD, L"hyperx#col04", 0xFF13, 0x0001, 62, 62, 0) });
        assert(ctx.out.empty() && raceQueries == before);
    }
    {   // A product that answered one family is asked with that family only.
        HidColl compx = Collection(0x2E3C, 0x0001, L"both#col01", 0xFF02, 0x0002, 17, 17, 0);
        HidColl raigor = Collection(0x2E3C, 0x0001, L"both#col02", 0xFFB5, 0x0001, 8, 8, 0);
        assert(Poll({ compx, raigor }).out.size() == 1);
        int compxBefore = compxQueries, raigorBefore = raigorQueries;
        auto ctx = Poll({ compx, raigor });
        assert(ctx.out.size() == 1 && ctx.out[0].key == L"auto:compx:2E3C:0001");
        assert(compxQueries > compxBefore && raigorQueries == raigorBefore);
    }
    {   // What was learned is on disk.
        const std::wstring path = sandbox + L"\\WirelessBattery\\autodetect.tsv";
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        assert(file != INVALID_HANDLE_VALUE);
        char buffer[4096] = {};
        DWORD bytesRead = 0;
        ReadFile(file, buffer, sizeof(buffer) - 1, &bytesRead, nullptr);
        CloseHandle(file);
        const std::string content(buffer, bytesRead);
        assert(content.find("compx:3738:00B0\t1\t") != std::string::npos);
        assert(content.find("raigor:32C2:0018\t0\t3\t") != std::string::npos);
    }
    std::puts("Auto-detect tests passed (bootloader names, memory on disk, back-off, known family only, Compx, Nordic status, Raigor, BLK, RACE, DriverCore, EVision, XIBERIA, NuPhy, Launcher, CBMouse, ATK Holtek, ICARUS, Sinowealth, BitMouse, Semico, Telink, YJX, exclusions, "
              "claimed, near layouts, Bluetooth, second interfaces).");
    return 0;
}
