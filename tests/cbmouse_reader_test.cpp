// The CBMouse 33-byte summed battery frame reader with a simulated HID transport: the AULA SC580 command
// (0x30) is tried first, the AJAZZ AJ179 command (0x10) second. Reply layouts from tests/aula_sc580_test.cpp
// (captured SC580 frames) and the AJ179 protocol in misc_mice.cpp PollAjazz.
#include "../src/drivers/drivers.h"

#include <cstdio>

bool CbmouseReadBattery(const HidColl& collection, int& percent, bool& charging);

namespace {

// 32-byte reply (report id already stripped by HidDev::Read) with its sum byte at 31.
std::vector<BYTE> Summed(std::initializer_list<BYTE> head) {
    std::vector<BYTE> reply(head);
    reply.resize(32, 0);
    unsigned sum = 0;
    for (int index = 4; index <= 30; ++index) sum += reply[index];
    reply[31] = (BYTE)sum;
    return reply;
}

// SC580 receiver, mouse awake on battery: 90%, charge state 0, online flag 1.
const std::vector<BYTE> kSc580Awake = Summed({ 0x30, 0x00, 0x01, 0x0B, 0x4D, 0x31, 0x33, 0x37, 0x01, 0x16, 0x11,
                                               0xAA, 0x00, 0x5A, 0x01 });
// SC580 cable while charging: charge state 1, fixed level 100.
const std::vector<BYTE> kSc580Charging = Summed({ 0x30, 0x00, 0x01, 0x0B, 0x4D, 0x31, 0x33, 0x37, 0x01, 0x16,
                                                  0x11, 0xAA, 0x01, 0x64, 0x01 });
// SC580 cable, charge complete: state 2 keeps its 100.
const std::vector<BYTE> kSc580Full = Summed({ 0x30, 0x00, 0x01, 0x0B, 0x4D, 0x31, 0x33, 0x37, 0x01, 0x16, 0x11,
                                              0xAA, 0x02, 0x64, 0x01 });
// AJ179 receiver, mouse on battery: 64%, charging 0, connected 1.
const std::vector<BYTE> kAjazzAwake = Summed({ 0x10, 0x00, 0x01, 0x0B, 0x4D, 0x31, 0x37, 0x39, 0x01, 0x16, 0x11,
                                               0xAA, 0x00, 0x40, 0x01 });
// Echoes with an all-zero payload: sum 0 matches the checksum byte 0.
const std::vector<BYTE> kSc580ZeroEcho = { 0x30, 0x00, 0x01, 0x0B };
const std::vector<BYTE> kAjazzZeroEcho = { 0x10, 0x00, 0x01, 0x0B };
// Level 101: outside 0..100.
const std::vector<BYTE> kSc580Over = Summed({ 0x30, 0x00, 0x01, 0x0B, 0x4D, 0x31, 0x33, 0x37, 0x01, 0x16, 0x11,
                                              0xAA, 0x00, 0x65, 0x01 });
const std::vector<BYTE> kAjazzOver = Summed({ 0x10, 0x00, 0x01, 0x0B, 0x4D, 0x31, 0x37, 0x39, 0x01, 0x16, 0x11,
                                              0xAA, 0x00, 0x65, 0x01 });

int failures = 0, writes = 0;
bool writeOk = true;
BYTE lastCommand = 0;
std::vector<std::vector<BYTE>> sc580Replies, ajazzReplies;
const char* current = "";

void Check(bool result, const char* expression, int line) {
    if (!result) {
        std::printf("FAIL %s:%d %s\n", current, line, expression);
        ++failures;
    }
}
#define CHECK(x) Check((x), #x, __LINE__)

void Reset() {
    writes = 0;
    writeOk = true;
    lastCommand = 0;
    sc580Replies.clear();
    ajazzReplies.clear();
}

HidColl Collection() {
    HidColl collection;
    collection.vid = 0x089D;
    collection.pid = 0x062F;
    collection.iface = 2;
    collection.path = L"receiver";
    collection.caps.UsagePage = 0xFF02;
    collection.caps.Usage = 0x0000;
    collection.caps.InputReportByteLength = collection.caps.OutputReportByteLength = 33;
    return collection;
}

}  // namespace

bool HidDev::Open(const HidColl& collection) {
    c_ = collection;
    return true;
}
void HidDev::Close() {}
void HidDev::Flush() {}
bool HidDev::Write(const std::vector<BYTE>& data, int) {
    ++writes;
    if (data.size() == 33 && data[1] == 0x30) {
        lastCommand = 0x30;
        std::vector<BYTE> expected(33, 0);
        expected[1] = 0x30;
        expected[3] = 0x01;
        CHECK(data == expected);
    } else if (data.size() == 2 && data[0] == 0x00 && data[1] == 0x10) {
        lastCommand = 0x10;
    } else {
        CHECK(false);
    }
    return writeOk;
}
int HidDev::Read(std::vector<BYTE>& buffer, int timeoutMs) {
    std::vector<std::vector<BYTE>>& queue = lastCommand == 0x30 ? sc580Replies : ajazzReplies;
    if (queue.empty()) {
        Sleep((DWORD)timeoutMs);  // a real timeout, as the production Read does
        return -1;
    }
    buffer = queue.front();
    queue.erase(queue.begin());
    return (int)buffer.size();
}
std::wstring HidProduct(const HidColl&) { return L"Wireless-Receiver"; }
std::wstring Hex4(USHORT value) {
    wchar_t buffer[8];
    swprintf(buffer, 8, L"%04X", value);
    return buffer;
}

int main() {
    int percent = -1;
    bool charging = false;

    current = "SC580 command accepted first, level and charge state decoded";
    Reset();
    sc580Replies = { kSc580Awake };
    CHECK(CbmouseReadBattery(Collection(), percent, charging));
    CHECK(percent == 90 && !charging);
    CHECK(writes == 1 && lastCommand == 0x30);

    current = "SC580 charging: byte 12 charge state 1, fixed 100 is not the level";
    Reset();
    sc580Replies = { kSc580Charging };
    percent = -1;
    charging = false;
    CHECK(CbmouseReadBattery(Collection(), percent, charging));
    CHECK(percent == -1 && charging);

    current = "SC580 charge state 2 (full): 100% and not charging";
    Reset();
    sc580Replies = { kSc580Full };
    percent = -1;
    charging = false;
    CHECK(CbmouseReadBattery(Collection(), percent, charging));
    CHECK(percent == 100 && !charging);

    current = "AJ179 fallback accepted after the SC580 command stays unanswered";
    Reset();
    ajazzReplies = { kAjazzAwake };
    percent = -1;
    charging = false;
    CHECK(CbmouseReadBattery(Collection(), percent, charging));
    CHECK(percent == 64 && !charging);
    CHECK(writes >= 2 && lastCommand == 0x10);

    current = "zero-payload echo rejected on both commands, outputs untouched";
    Reset();
    sc580Replies = { kSc580ZeroEcho };
    ajazzReplies = { kAjazzZeroEcho };
    percent = 42;
    charging = true;
    CHECK(!CbmouseReadBattery(Collection(), percent, charging));
    CHECK(percent == 42 && charging);

    current = "level above 100 rejected on both commands";
    Reset();
    sc580Replies = { kSc580Over };
    ajazzReplies = { kAjazzOver };
    percent = 42;
    charging = true;
    CHECK(!CbmouseReadBattery(Collection(), percent, charging));
    CHECK(percent == 42 && charging);

    current = "sum mismatch rejected on both commands";
    Reset();
    auto sc580Damaged = kSc580Awake;
    sc580Damaged[31] ^= 0xFF;
    sc580Replies = { sc580Damaged };
    auto ajazzDamaged = kAjazzAwake;
    ajazzDamaged[31] ^= 0xFF;
    ajazzReplies = { ajazzDamaged };
    percent = 42;
    charging = true;
    CHECK(!CbmouseReadBattery(Collection(), percent, charging));
    CHECK(percent == 42 && charging);

    if (failures) {
        std::printf("CBMouse reader: %d failed checks\n", failures);
        return 1;
    }
    std::puts("CBMouse reader tests passed (SC580, AJ179 fallback, charging, zero echo, bounds, checksum).");
}
