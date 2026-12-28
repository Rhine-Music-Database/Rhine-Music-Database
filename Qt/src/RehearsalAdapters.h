#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSet>
#include <optional>
#include <QtCore/qt_windows.h>
#include <d3d12.h>
#include <dxcore.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

namespace RehearsalAdapters {
using Microsoft::WRL::ComPtr;

// Older Windows versions lack DXCore. Probe UMA only on this fallback path.
inline std::optional<bool> queryUma(IDXGIAdapter1 *adapter) {
    const auto module = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) {
        return std::nullopt;
    }
    const auto unload = qScopeGuard([module] { FreeLibrary(module); });
    const auto create =
        reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(module, "D3D12CreateDevice"));
    ComPtr<ID3D12Device> device;
    D3D12_FEATURE_DATA_ARCHITECTURE architecture{};
    if (!create || FAILED(create(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf()))) ||
        FAILED(
            device->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE, &architecture, sizeof(architecture)))) {
        return std::nullopt;
    }
    return architecture.UMA != FALSE;
}

inline std::optional<QJsonArray> enumerate() {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
        return std::nullopt;
    }
    const auto module = LoadLibraryExW(L"dxcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto unload = qScopeGuard([module] {
        if (module) {
            FreeLibrary(module);
        }
    });
    ComPtr<IDXCoreAdapterFactory> core;
    if (module) {
        using CreateFactory = HRESULT(WINAPI *)(REFIID, void **);
        if (auto create =
                reinterpret_cast<CreateFactory>(GetProcAddress(module, "DXCoreCreateAdapterFactory"))) {
            create(IID_PPV_ARGS(core.GetAddressOf()));
        }
    }

    // Pass the original DXGI index to the worker as DirectML's device_id.
    QSet<quint64> seen;
    QJsonArray adapters;
    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        const auto hr = factory->EnumAdapters1(index, adapter.GetAddressOf());
        if (hr == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (FAILED(hr)) {
            return std::nullopt;
        }
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) ||
            (desc.Flags & (DXGI_ADAPTER_FLAG_SOFTWARE | DXGI_ADAPTER_FLAG_REMOTE))) {
            continue;
        }
        const auto luid = desc.AdapterLuid;
        const quint64 key = (quint64(luid.HighPart) << 32) | luid.LowPart;
        if (seen.contains(key)) {
            continue;
        }

        bool isIntegrated = false;
        ComPtr<IDXCoreAdapter> info;
        if (!core || FAILED(core->GetAdapterByLuid(luid, info.GetAddressOf())) ||
            FAILED(info->GetProperty(DXCoreAdapterProperty::IsIntegrated, &isIntegrated))) {
            const auto uma = queryUma(adapter.Get());
            if (!uma) {
                continue;
            }
            isIntegrated = *uma;
        }
        seen.insert(key);
        adapters.append(QJsonObject{{"index", int(index)},
                                    {"name", QString::fromWCharArray(desc.Description)},
                                    {"integrated", isIntegrated}});
    }
    return adapters;
}
}
