#include "../src/drivers/wgi_battery.h"
#include <cassert>
#include <cstdio>

int main() {
    // Microsoft and GameSir keep the existing Windows.Gaming.Input path.
    assert(WgiHasRealBattery(0x045E, 0x0B12));
    assert(WgiHasRealBattery(0x3537, 0x105E));

    // The Ultimate 3 for Xbox was the reason 8BitDo's vendor id was allowed.
    assert(WgiHasRealBattery(0x2DC8, 0x2072));

    // Ultimate 2C on its 2.4 GHz dongle or USB cable reports a constant full battery.
    assert(!WgiHasRealBattery(0x2DC8, 0x310A));

    // Other 8BitDo modes are unchanged by the exception.
    assert(WgiHasRealBattery(0x2DC8, 0x301B));
    assert(WgiHasRealBattery(0x2DC8, 0x6012));

    // An unrelated vendor must not be treated as an Xbox controller.
    assert(!WgiHasRealBattery(0x046D, 0xC547));
    assert(!WgiHasRealBattery(0x0000, 0x0000));

    std::puts("wgi_battery_test: all passed");
    return 0;
}
