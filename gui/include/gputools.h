// pcsplay: GPU info and driver frame-generation helpers (NVIDIA Smooth Motion, AMD Fluid Motion Frames).
// Those two features live in the graphics driver; an app can't switch them on through a public API.
// What we can do: tell which GPUs are present, make Windows run pcsplay on the right one,
// and open the driver's control app.
#pragma once

#include <QObject>
#include <QVariantList>

class GpuTools : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList adapters READ adapters CONSTANT)
    Q_PROPERTY(bool hasNvidia READ hasNvidia CONSTANT)
    Q_PROPERTY(bool hasAmd READ hasAmd CONSTANT)
    Q_PROPERTY(bool amdIsIntegrated READ amdIsIntegrated CONSTANT)
    Q_PROPERTY(int appGpuPreference READ appGpuPreference NOTIFY appGpuPreferenceChanged)
    Q_PROPERTY(bool nvidiaAppInstalled READ nvidiaAppInstalled CONSTANT)
    Q_PROPERTY(bool amdSoftwareInstalled READ amdSoftwareInstalled CONSTANT)

public:
    explicit GpuTools(QObject *parent = nullptr);

    QVariantList adapters() const { return adapter_list; }
    bool hasNvidia() const { return has_nvidia; }
    bool hasAmd() const { return has_amd; }
    bool amdIsIntegrated() const { return amd_integrated; }
    // Windows "Graphics settings" choice for this exe: 0 = let Windows decide, 1 = power saving, 2 = high performance
    int appGpuPreference() const;
    bool nvidiaAppInstalled() const { return !nvidia_app.isEmpty(); }
    bool amdSoftwareInstalled() const { return !amd_app.isEmpty(); }

    Q_INVOKABLE bool setAppGpuPreference(int pref);
    Q_INVOKABLE bool openNvidiaApp();
    Q_INVOKABLE bool openAmdSoftware();
    Q_INVOKABLE void openWindowsGraphicsSettings();

signals:
    void appGpuPreferenceChanged();

private:
    QVariantList adapter_list;
    bool has_nvidia = false;
    bool has_amd = false;
    bool amd_integrated = false;
    QString nvidia_app;
    QString amd_app;
};
