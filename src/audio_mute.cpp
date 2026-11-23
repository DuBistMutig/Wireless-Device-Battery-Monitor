#include "audio_mute.h"

#include <windows.h>
#include <cwchar>
#include <mmdeviceapi.h>
#include <endpointvolume.h>

namespace audio_mute {
namespace {

IAudioEndpointVolume* DefaultVolume(IMMDeviceEnumerator* en, EDataFlow flow, ERole role, LPWSTR* id) {
    IMMDevice* dev = nullptr;
    if (FAILED(en->GetDefaultAudioEndpoint(flow, role, &dev)) || !dev) return nullptr;
    IAudioEndpointVolume* vol = nullptr;
    if (FAILED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr, (void**)&vol))) vol = nullptr;
    if (vol && id && FAILED(dev->GetId(id))) *id = nullptr;
    dev->Release();
    return vol;
}

}  // namespace

int Toggle(Flow flow) {
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int result = -1;
    IMMDeviceEnumerator* en = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IMMDeviceEnumerator),
                                   (void**)&en)) && en) {
        EDataFlow f = flow == Flow::Capture ? eCapture : eRender;
        LPWSTR consoleId = nullptr, commsId = nullptr;
        IAudioEndpointVolume* console = DefaultVolume(en, f, eConsole, &consoleId);
        IAudioEndpointVolume* comms = DefaultVolume(en, f, eCommunications, &commsId);
        // The state follows the main default device; the communications default follows it when it differs.
        IAudioEndpointVolume* lead = console ? console : comms;
        BOOL muted = FALSE;
        if (lead && SUCCEEDED(lead->GetMute(&muted))) {
            BOOL target = muted ? FALSE : TRUE;
            if (SUCCEEDED(lead->SetMute(target, nullptr))) {
                result = target ? 1 : 0;
                bool same = consoleId && commsId && wcscmp(consoleId, commsId) == 0;
                if (console && comms && !same) comms->SetMute(target, nullptr);
            }
        }
        if (console) console->Release();
        if (comms) comms->Release();
        CoTaskMemFree(consoleId);
        CoTaskMemFree(commsId);
        en->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}

}  // namespace audio_mute
