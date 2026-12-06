#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <dwmapi.h>

#include "Platform.h"

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace Platform
{
    juce::String getDefaultOutputName()
    {
        const HRESULT init = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
        juce::String result;

        IMMDeviceEnumerator* enumerator = nullptr;

        if (SUCCEEDED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                         __uuidof (IMMDeviceEnumerator), (void**) &enumerator)))
        {
            IMMDevice* device = nullptr;

            if (SUCCEEDED (enumerator->GetDefaultAudioEndpoint (eRender, eConsole, &device)))
            {
                IPropertyStore* props = nullptr;

                if (SUCCEEDED (device->OpenPropertyStore (STGM_READ, &props)))
                {
                    PROPVARIANT value;
                    PropVariantInit (&value);

                    if (SUCCEEDED (props->GetValue (PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR)
                        result = juce::String (value.pwszVal);

                    PropVariantClear (&value);
                    props->Release();
                }

                device->Release();
            }

            enumerator->Release();
        }

        if (SUCCEEDED (init))
            CoUninitialize();

        return result;
    }

    double getDeviceMixRate (const juce::String& friendlyName, bool isOutput)
    {
        const HRESULT init = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
        double rate = 0.0;

        IMMDeviceEnumerator* enumerator = nullptr;

        if (SUCCEEDED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                         __uuidof (IMMDeviceEnumerator), (void**) &enumerator)))
        {
            IMMDeviceCollection* devices = nullptr;

            if (SUCCEEDED (enumerator->EnumAudioEndpoints (isOutput ? eRender : eCapture, DEVICE_STATE_ACTIVE, &devices)))
            {
                UINT count = 0;
                devices->GetCount (&count);

                for (UINT i = 0; i < count && rate == 0.0; ++i)
                {
                    IMMDevice* device = nullptr;
                    if (FAILED (devices->Item (i, &device)))
                        continue;

                    IPropertyStore* props = nullptr;
                    juce::String name;

                    if (SUCCEEDED (device->OpenPropertyStore (STGM_READ, &props)))
                    {
                        PROPVARIANT value;
                        PropVariantInit (&value);
                        if (SUCCEEDED (props->GetValue (PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR)
                            name = juce::String (value.pwszVal);
                        PropVariantClear (&value);
                        props->Release();
                    }

                    if (name == friendlyName)
                    {
                        IAudioClient* client = nullptr;

                        if (SUCCEEDED (device->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, (void**) &client)))
                        {
                            WAVEFORMATEX* format = nullptr;

                            if (SUCCEEDED (client->GetMixFormat (&format)) && format != nullptr)
                            {
                                rate = (double) format->nSamplesPerSec;
                                CoTaskMemFree (format);
                            }

                            client->Release();
                        }
                    }

                    device->Release();
                }

                devices->Release();
            }

            enumerator->Release();
        }

        if (SUCCEEDED (init))
            CoUninitialize();

        return rate;
    }

    void openSoundControlPanel()
    {
        juce::File (juce::File::getSpecialLocation (juce::File::windowsSystemDirectory).getChildFile ("control.exe"))
            .startAsProcess ("mmsys.cpl");
    }

    void startWindowDrag (void* hwnd)
    {
        if (hwnd == nullptr)
            return;

        // Windows verschiebt das Fenster selbst (wie an einer Titelleiste: Einrasten am Rand, Aero Snap)
        ReleaseCapture();
        SendMessage ((HWND) hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    }

    void setRoundedCorners (void* hwnd)
    {
        if (hwnd == nullptr)
            return;

        // DWMWA_WINDOW_CORNER_PREFERENCE = 33, DWMWCP_ROUND = 2 (Windows 11; ältere Windows ignorieren es)
        const DWORD preference = 2;
        DwmSetWindowAttribute ((HWND) hwnd, 33, &preference, sizeof (preference));
    }
}
