#pragma once
#include <cstdint>

// Windows.Gaming.Input reports real remaining/full capacities for these controllers.
//
// 8BitDo's Ultimate 2C (2DC8:310A) is the exception. In 2.4 GHz / XInput mode it
// presents as a wired Xbox pad and always answers with 1000/1000 mWh, so dividing
// the report by the full capacity would show a fabricated, constant 100%.
// The vendor HID driver cannot read this pad in that mode either (issues #467, #745).
inline bool WgiHasRealBattery(uint16_t vid, uint16_t pid) {
    return vid == 0x045E || vid == 0x3537 || (vid == 0x2DC8 && pid != 0x310A);
}
