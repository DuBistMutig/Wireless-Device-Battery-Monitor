#pragma once
// Rules of the auto-detect pass (autodetect.cpp) that need no hardware. Kept free of Win32 so a
// unit test can check them.
#include <cstdint>
#include <cstdio>
#include <cwctype>
#include <map>
#include <sstream>
#include <string>

namespace autodetect {

// Products that never get a family query. Each one is known to misbehave when sent a frame it
// doesn't expect, or is a whole vendor whose devices other drivers already handle carefully:
//   0ECB:20D9         AKG N9 Hybrid Airoha dongle: a mismatched RACE frame locks its HID channel
//                     until a physical replug
//   03F0:0D93         HyperX Cloud Stinger 2 Wireless: bursts of queries knocked the receiver off
//   054C / 045E / 057E  Sony, Microsoft and Nintendo controllers: report-mode changes broke game input
inline bool NeverProbe(uint16_t vendorId, uint16_t productId) {
    if (vendorId == 0x054C || vendorId == 0x045E || vendorId == 0x057E) return true;
    struct Id { uint16_t vid, pid; };
    static const Id kIds[] = { { 0x0ECB, 0x20D9 }, { 0x03F0, 0x0D93 } };
    for (const Id& id : kIds)
        if (id.vid == vendorId && id.pid == productId) return true;
    return false;
}

// A bootloader or firmware updater must never get a battery query: a frame meant for the running
// firmware can mean "erase" or "jump" to a loader there. Product names that say so are skipped.
inline bool LooksLikeBootloader(const std::wstring& productName) {
    std::wstring lower;
    for (wchar_t character : productName) lower += (wchar_t)std::towlower(character);
    for (const wchar_t* part : { L"boot", L"dfu", L"firmware", L"upgrade", L"updater" })
        if (lower.find(part) != std::wstring::npos) return true;
    // Short words only as whole words: "isp" is also inside "display".
    for (const std::wstring word : { L"isp", L"ota" }) {
        for (size_t position = lower.find(word); position != std::wstring::npos; position = lower.find(word, position + 1)) {
            bool left = position == 0 || !std::iswalnum(lower[position - 1]);
            bool right = position + word.size() >= lower.size() || !std::iswalnum(lower[position + word.size()]);
            if (left && right) return true;
        }
    }
    return false;
}

// One family's query on one product, e.g. "compx:3738:00B0".
inline std::string Key(const char* family, uint16_t vendorId, uint16_t productId) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%s:%04X:%04X", family, vendorId, productId);
    return buffer;
}

// What the pass has learned, kept on disk so an app restart neither forgets a device's family nor
// starts probing silent devices again. A product that answered a family once is asked with that
// family only, on every poll. One that never answered gets the next two polls, then waits 5, 10, 20
// and 40 minutes, then an hour each time, so a device of another protocol sees only a few foreign
// frames. Nothing changes once every device is known, so the file is not rewritten then.
class Memory {
public:
    bool ShouldTry(const std::string& key, uint64_t nowSeconds) const {
        auto found = entries_.find(key);
        return found == entries_.end() || found->second.confirmed || nowSeconds >= found->second.nextTrySeconds;
    }

    bool Confirmed(const std::string& key) const {
        auto found = entries_.find(key);
        return found != entries_.end() && found->second.confirmed;
    }

    void Record(const std::string& key, bool answered, uint64_t nowSeconds) {
        Entry& entry = entries_[key];
        if (entry.confirmed) return;  // known to speak this family, maybe only silent right now
        if (answered) {
            entry = Entry{ true, 0, 0 };
        } else {
            entry.misses++;
            entry.nextTrySeconds = nowSeconds + DelayAfterMisses(entry.misses);
        }
        changed_ = true;
    }

    static uint64_t DelayAfterMisses(int misses) {
        if (misses <= 2) return 0;
        const int doublings = misses - 3;  // third miss: 5 minutes
        return doublings >= 4 ? 3600 : (uint64_t)300 << doublings;
    }

    // One line per entry: key, confirmed (0/1), misses, next try (Unix seconds), tab separated.
    std::string Serialize() const {
        std::string text;
        for (const auto& [key, entry] : entries_)
            text += key + "\t" + (entry.confirmed ? "1" : "0") + "\t" + std::to_string(entry.misses) + "\t" +
                    std::to_string(entry.nextTrySeconds) + "\n";
        return text;
    }

    void Parse(const std::string& text) {
        std::istringstream lines(text);
        std::string line;
        while (std::getline(lines, line)) {
            std::istringstream fields(line);
            std::string key;
            int confirmed = 0, misses = 0;
            uint64_t nextTrySeconds = 0;
            if (std::getline(fields, key, '\t') && !key.empty() && fields >> confirmed >> misses >> nextTrySeconds)
                entries_[key] = Entry{ confirmed != 0, misses, nextTrySeconds };
        }
    }

    bool Changed() const { return changed_; }
    void Saved() { changed_ = false; }

private:
    struct Entry {
        bool confirmed = false;
        int misses = 0;
        uint64_t nextTrySeconds = 0;
    };
    std::map<std::string, Entry> entries_;
    bool changed_ = false;
};

}  // namespace autodetect
