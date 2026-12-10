#pragma once
// Where a strip goes on a taskbar (used by the Now Playing strip): pure maths on rectangles, no Windows calls,
// so it is unit-tested (tests/strip_place_test.cpp). widget::ReadTaskbar() fills a Taskbar from the real one.
//
// Everything is worked out along the bar: x on a horizontal bar, y on a vertical (left / right) one. On a
// right-to-left horizontal bar (Arabic, Hebrew) x is mirrored first, so the notification area is always at the
// far end. The parts that must stay uncovered (the notification area and everything after it, the taskbar
// apps, the battery strip and other widgets) are blocked; the strip goes into a free gap between them, keeping
// `gap` pixels from its neighbours, or nowhere when the chosen spot has no room.
#include <algorithm>
#include <vector>

namespace strip_place {

struct Rect {
    int left = 0, top = 0, right = 0, bottom = 0;
};

enum class Spot {
    NextToLevels,  // just before the battery levels / notification area (packed against them)
    FarLeft,       // the first free gap from the start of the bar (the far end on a right-to-left bar)
    AfterApps,     // right after the last task button
    Centre,        // centred in the widest free gap
};

struct Taskbar {
    Rect bar;                  // the taskbar, screen coordinates
    bool vertical = false;     // docked left / right: positions run top to bottom
    bool rtl = false;          // right-to-left layout: the notification area is at the left end
    bool hasTray = false;
    Rect tray;                 // notification area or clock; it and everything after it stay clear
    bool hasApps = false;
    Rect apps;                 // Start through the last task button
    std::vector<Rect> others;  // battery strip, Widgets button, other apps' widgets: never covered
};

namespace detail {
struct Span {
    int lo, hi;
};
// Start / end of `r` along the bar, mirrored on a right-to-left horizontal bar.
inline Span Along(const Taskbar& t, const Rect& r) {
    if (t.vertical) return { r.top, r.bottom };
    if (t.rtl) return { -r.right, -r.left };
    return { r.left, r.right };
}
}  // namespace detail

// `length`: the strip's size along the bar; `thickness`: across it (it must fit in the bar). On success `out` is
// the strip's rectangle in screen coordinates, centred across the bar.
inline bool Place(const Taskbar& t, Spot spot, int length, int thickness, int gap, Rect& out) {
    using detail::Span;
    const int barThick = t.vertical ? t.bar.right - t.bar.left : t.bar.bottom - t.bar.top;
    if (length <= 0 || thickness <= 0 || thickness > barThick) return false;
    if (spot == Spot::AfterApps && !t.hasApps) spot = Spot::NextToLevels;  // apps not measured (yet)
    if (spot == Spot::NextToLevels && !t.hasTray) return false;
    const Span bar = detail::Along(t, t.bar);

    std::vector<Span> blocked;
    auto block = [&](const Rect& r) {
        // Only what lies across the bar (a window above or beside it is no obstacle).
        bool across = t.vertical ? r.right > t.bar.left && r.left < t.bar.right : r.bottom > t.bar.top && r.top < t.bar.bottom;
        Span s = detail::Along(t, r);
        if (across && s.hi > s.lo) blocked.push_back({ std::max(s.lo, bar.lo), std::min(s.hi, bar.hi) });
    };
    int trayLo = bar.hi;
    if (t.hasTray) {
        trayLo = std::min(bar.hi, detail::Along(t, t.tray).lo);
        blocked.push_back({ trayLo, bar.hi });
    }
    int appsHi = bar.lo;
    if (t.hasApps) {
        appsHi = detail::Along(t, t.apps).hi;
        block(t.apps);
    }
    for (const Rect& r : t.others) block(r);
    std::sort(blocked.begin(), blocked.end(), [](const Span& a, const Span& b) { return a.lo < b.lo; });

    // Free gaps between the blocked spans, in order along the bar.
    std::vector<Span> gaps;
    int at = bar.lo;
    for (const Span& b : blocked) {
        if (b.hi <= b.lo) continue;
        if (b.lo > at) gaps.push_back({ at, b.lo });
        at = std::max(at, b.hi);
    }
    if (at < bar.hi) gaps.push_back({ at, bar.hi });
    auto fits = [&](const Span& g) { return g.hi - g.lo >= length + 2 * gap; };

    int lo = 0;
    bool found = false;
    switch (spot) {
        case Spot::NextToLevels:  // the nearest gap before the tray that fits, never past the task buttons
            for (auto g = gaps.rbegin(); g != gaps.rend() && !found; ++g)
                if (g->hi <= trayLo && (!t.hasApps || g->lo >= appsHi) && fits(*g)) lo = g->hi - gap - length, found = true;
            break;
        case Spot::FarLeft:
            for (const Span& g : gaps)
                if (fits(g)) { lo = g.lo + gap; found = true; break; }
            break;
        case Spot::AfterApps:
            for (const Span& g : gaps)
                if (g.lo >= appsHi && g.hi <= trayLo && fits(g)) { lo = g.lo + gap; found = true; break; }
            break;
        case Spot::Centre: {
            const Span* best = nullptr;
            for (const Span& g : gaps)
                if (g.hi <= trayLo && fits(g) && (!best || g.hi - g.lo > best->hi - best->lo)) best = &g;
            if (best) lo = best->lo + (best->hi - best->lo - length) / 2, found = true;
            break;
        }
    }
    if (!found) return false;

    const int across = (barThick - thickness) / 2;
    if (t.vertical) {
        out = { t.bar.left + across, lo, t.bar.left + across + thickness, lo + length };
    } else {
        int x = t.rtl ? -(lo + length) : lo;  // back from mirrored coordinates
        out = { x, t.bar.top + across, x + length, t.bar.top + across + thickness };
    }
    return true;
}

// Saved position of a floating window: where it sits in a monitor's work area, as fractions (0..10000) of the
// room it can move in, so it keeps its place (a corner stays a corner) when the resolution changes.
inline Rect FloatRect(const Rect& work, int w, int h, int margin, int fx, int fy) {
    auto put = [](int lo, int hi, int size, int margin, int f) {
        int room = hi - lo - 2 * margin - size;
        if (room <= 0) return lo + std::max(0, (hi - lo - size) / 2);  // smaller than the window: centre it
        return lo + margin + (int)((long long)room * std::clamp(f, 0, 10000) / 10000);
    };
    int x = put(work.left, work.right, w, margin, fx), y = put(work.top, work.bottom, h, margin, fy);
    return { x, y, x + w, y + h };
}

// The fractions FloatRect() takes for a window at (x, y), clamped into the work area.
inline void FloatFractions(const Rect& work, int w, int h, int margin, int x, int y, int& fx, int& fy) {
    auto frac = [](int lo, int hi, int size, int margin, int v) {
        int room = hi - lo - 2 * margin - size;
        if (room <= 0) return 5000;
        return (int)std::clamp((long long)(v - lo - margin) * 10000 / room, 0LL, 10000LL);
    };
    fx = frac(work.left, work.right, w, margin, x);
    fy = frac(work.top, work.bottom, h, margin, y);
}

}  // namespace strip_place
