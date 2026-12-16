// pcsplay: GPU info and driver frame-generation helpers (see gputools.h)
#include "gputools.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QUrl>

#ifdef Q_OS_WINDOWS
#include <windows.h>
#include <dxgi.h>

static const wchar_t *kGpuPrefKey = L"Software\\Microsoft\\DirectX\\UserGpuPreferences";

static std::wstring exePathW()
{
    return QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
}
#endif

GpuTools::GpuTools(QObject *parent)
    : QObject(parent)
{
#ifdef Q_OS_WINDOWS
    IDXGIFactory1 *factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory)))) {
        IDXGIAdapter1 *adapter = nullptr;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; i++) {
            DXGI_ADAPTER_DESC1 desc = {};
            adapter->GetDesc1(&desc);
            adapter->Release();
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
                continue;
            QString vendor = QStringLiteral("Other");
            if (desc.VendorId == 0x10DE) vendor = QStringLiteral("NVIDIA");
            else if (desc.VendorId == 0x1002) vendor = QStringLiteral("AMD");
            else if (desc.VendorId == 0x8086) vendor = QStringLiteral("Intel");
            // Integrated GPUs have little or no dedicated memory.
            const bool integrated = desc.DedicatedVideoMemory < 512ull * 1024 * 1024;
            QVariantMap m;
            m["name"] = QString::fromWCharArray(desc.Description);
            m["vendor"] = vendor;
            m["integrated"] = integrated;
            m["vramMB"] = qulonglong(desc.DedicatedVideoMemory / (1024 * 1024));
            adapter_list.append(m);
            if (vendor == QLatin1String("NVIDIA"))
                has_nvidia = true;
            if (vendor == QLatin1String("AMD")) {
                has_amd = true;
                amd_integrated = integrated;
            }
        }
        factory->Release();
    }
#endif
    for (const QString &p : { QStringLiteral("C:/Program Files/NVIDIA Corporation/NVIDIA App/CEF/NVIDIA App.exe") })
        if (QFile::exists(p)) nvidia_app = p;
    for (const QString &p : { QStringLiteral("C:/Program Files/AMD/CNext/CNext/RadeonSoftware.exe") })
        if (QFile::exists(p)) amd_app = p;
}

int GpuTools::appGpuPreference() const
{
#ifdef Q_OS_WINDOWS
    wchar_t buf[128] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kGpuPrefKey, exePathW().c_str(), RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
        return 0;
    const QString v = QString::fromWCharArray(buf);
    if (v.contains(QLatin1String("GpuPreference=2"))) return 2;
    if (v.contains(QLatin1String("GpuPreference=1"))) return 1;
#endif
    return 0;
}

// Same per-app setting as Windows Settings > System > Display > Graphics. Takes effect on the next start.
bool GpuTools::setAppGpuPreference(int pref)
{
#ifdef Q_OS_WINDOWS
    const std::wstring name = exePathW();
    LSTATUS r;
    if (pref <= 0) {
        HKEY key;
        r = RegOpenKeyExW(HKEY_CURRENT_USER, kGpuPrefKey, 0, KEY_SET_VALUE, &key);
        if (r == ERROR_SUCCESS) {
            r = RegDeleteValueW(key, name.c_str());
            RegCloseKey(key);
        }
        if (r == ERROR_FILE_NOT_FOUND)
            r = ERROR_SUCCESS;
    } else {
        const std::wstring value = L"GpuPreference=" + std::to_wstring(pref) + L";";
        r = RegSetKeyValueW(HKEY_CURRENT_USER, kGpuPrefKey, name.c_str(), REG_SZ, value.c_str(),
                            DWORD((value.size() + 1) * sizeof(wchar_t)));
    }
    emit appGpuPreferenceChanged();
    return r == ERROR_SUCCESS;
#else
    Q_UNUSED(pref);
    return false;
#endif
}

bool GpuTools::openNvidiaApp()
{
    return !nvidia_app.isEmpty() && QProcess::startDetached(nvidia_app, {});
}

bool GpuTools::openAmdSoftware()
{
    return !amd_app.isEmpty() && QProcess::startDetached(amd_app, {});
}

void GpuTools::openWindowsGraphicsSettings()
{
    QDesktopServices::openUrl(QUrl(QStringLiteral("ms-settings:display-advancedgraphics")));
}
