/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "displaysync.h"
#include "utils/guardedthread.h"

#include <QCoreApplication>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi.h>

#include <ext/adl/adl_sdk.h>

// NVAPI's headers are written for MSVC (SAL annotations, __cdecl in function types).
#ifdef _MSC_VER
#define CPLAY_HAVE_NVAPI 1
#include <ext/nvapi/nvapi.h>
#include <ext/nvapi/nvapi_interface.h>
#endif
#endif

namespace {

QString tr(const char *text) {
    return QCoreApplication::translate("DisplaySync", text);
}

QString hzText(double hz) {
    return hz > 0.0 ? QStringLiteral("%1 Hz").arg(hz, 0, 'f', hz == std::floor(hz) ? 0 : 3) : tr("? Hz");
}

#ifdef _WIN32

struct GpuInfo {
    QString name;
    QString vendor;
    QString driver;     // Windows driver version, e.g. 32.0.16.1088
    QString driverUser; // the vendor's own number where known (NVIDIA 610.88)
    LUID luid{};
};

struct DisplayInfo {
    QString device;  // \\.\DISPLAY1
    QString monitor; // friendly monitor name
    LUID adapter{};
    QString gpu;
    int width = 0, height = 0;             // desktop mode
    int signalWidth = 0, signalHeight = 0; // signal sent to the display
    double hz = 0.0;                       // exact vertical refresh of the signal
    bool primary = false;
    bool used = false;   // a C-Play output window is on it
    bool covers = false; // that window covers the whole display
    QVariantMap extra;   // vendor sync state of this display
};

bool sameLuid(const LUID &a, const LUID &b) {
    return a.LowPart == b.LowPart && a.HighPart == b.HighPart;
}

QString vendorName(UINT id) {
    switch (id) {
    case 0x10DE: return QStringLiteral("NVIDIA");
    case 0x1002:
    case 0x1022: return QStringLiteral("AMD");
    case 0x8086: return QStringLiteral("Intel");
    default: return QStringLiteral("0x%1").arg(id, 4, 16, QLatin1Char('0'));
    }
}

std::vector<GpuInfo> collectGpus() {
    std::vector<GpuInfo> gpus;
    IDXGIFactory1 *factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory))))
        return gpus;
    for (UINT i = 0;; ++i) {
        IDXGIAdapter1 *adapter = nullptr;
        if (factory->EnumAdapters1(i, &adapter) == DXGI_ERROR_NOT_FOUND)
            break;
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            GpuInfo gpu;
            gpu.name = QString::fromWCharArray(desc.Description);
            gpu.vendor = vendorName(desc.VendorId);
            gpu.luid = desc.AdapterLuid;
            LARGE_INTEGER version{};
            if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version))) {
                const unsigned p1 = HIWORD(version.HighPart), p2 = LOWORD(version.HighPart);
                const unsigned p3 = HIWORD(version.LowPart), p4 = LOWORD(version.LowPart);
                gpu.driver = QStringLiteral("%1.%2.%3.%4").arg(p1).arg(p2).arg(p3).arg(p4);
                if (desc.VendorId == 0x10DE) {
                    // 32.0.16.1088 is NVIDIA 610.88: the last digit of the third part and the fourth.
                    const unsigned n = (p3 % 10) * 10000 + p4;
                    gpu.driverUser = QStringLiteral("%1.%2").arg(n / 100).arg(n % 100, 2, 10, QLatin1Char('0'));
                }
            }
            gpus.push_back(gpu);
        }
        adapter->Release();
    }
    factory->Release();
    return gpus;
}

std::vector<DisplayInfo> collectDisplays(const std::vector<GpuInfo> &gpus) {
    std::vector<DisplayInfo> displays;
    UINT32 numPaths = 0, numModes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &numPaths, &numModes) != ERROR_SUCCESS)
        return displays;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(numPaths);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(numModes);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &numPaths, paths.data(), &numModes, modes.data(), nullptr) !=
        ERROR_SUCCESS)
        return displays;
    paths.resize(numPaths);
    modes.resize(numModes);

    for (const DISPLAYCONFIG_PATH_INFO &path : paths) {
        DisplayInfo d;
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = path.sourceInfo.adapterId;
        source.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS)
            d.device = QString::fromWCharArray(source.viewGdiDeviceName);
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        target.header.size = sizeof(target);
        target.header.adapterId = path.targetInfo.adapterId;
        target.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&target.header) == ERROR_SUCCESS)
            d.monitor = QString::fromWCharArray(target.monitorFriendlyDeviceName);
        d.adapter = path.targetInfo.adapterId;

        if (path.sourceInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
            path.sourceInfo.modeInfoIdx < modes.size() &&
            modes[path.sourceInfo.modeInfoIdx].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
            const DISPLAYCONFIG_SOURCE_MODE &mode = modes[path.sourceInfo.modeInfoIdx].sourceMode;
            d.width = static_cast<int>(mode.width);
            d.height = static_cast<int>(mode.height);
            d.primary = mode.position.x == 0 && mode.position.y == 0;
        }
        if (path.targetInfo.modeInfoIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
            path.targetInfo.modeInfoIdx < modes.size() &&
            modes[path.targetInfo.modeInfoIdx].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_TARGET) {
            const DISPLAYCONFIG_VIDEO_SIGNAL_INFO &signal =
                modes[path.targetInfo.modeInfoIdx].targetMode.targetVideoSignalInfo;
            d.signalWidth = static_cast<int>(signal.activeSize.cx);
            d.signalHeight = static_cast<int>(signal.activeSize.cy);
            if (signal.vSyncFreq.Denominator != 0)
                d.hz = static_cast<double>(signal.vSyncFreq.Numerator) / signal.vSyncFreq.Denominator;
        }
        if (d.hz <= 0.0 && path.targetInfo.refreshRate.Denominator != 0)
            d.hz = static_cast<double>(path.targetInfo.refreshRate.Numerator) / path.targetInfo.refreshRate.Denominator;

        for (const GpuInfo &gpu : gpus) {
            if (sameLuid(gpu.luid, d.adapter))
                d.gpu = gpu.name;
        }
        displays.push_back(d);
    }
    return displays;
}

// Marks the displays the given windows are on, and whether a window covers its display.
void markWindows(std::vector<DisplayInfo> &displays, const std::vector<void *> &windows) {
    for (void *ptr : windows) {
        HWND handle = static_cast<HWND>(ptr);
        if (!handle || !IsWindow(handle))
            continue;
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &info))
            continue;
        const QString device = QString::fromWCharArray(info.szDevice);
        RECT client{};
        bool covers = false;
        if (GetClientRect(handle, &client)) {
            POINT topLeft{client.left, client.top};
            POINT bottomRight{client.right, client.bottom};
            if (ClientToScreen(handle, &topLeft) && ClientToScreen(handle, &bottomRight)) {
                covers = topLeft.x <= info.rcMonitor.left && topLeft.y <= info.rcMonitor.top &&
                         bottomRight.x >= info.rcMonitor.right && bottomRight.y >= info.rcMonitor.bottom;
            }
        }
        for (DisplayInfo &d : displays) {
            if (d.device.compare(device, Qt::CaseInsensitive) == 0) {
                d.used = true;
                d.covers = d.covers || covers;
            }
        }
    }
}

// The scale of a reported refresh rate is not documented everywhere: pick the one (Hz, mHz or
// 1/10000 Hz) that matches the display's own refresh rate.
double scaledRefresh(double raw, double reference) {
    if (raw <= 0.0)
        return 0.0;
    const double candidates[] = {raw, raw / 1000.0, raw / 10000.0};
    if (reference > 0.0) {
        double best = candidates[0];
        for (double c : candidates) {
            if (std::abs(c - reference) < std::abs(best - reference))
                best = c;
        }
        return best;
    }
    return raw < 1000.0 ? raw : (raw < 300000.0 ? raw / 1000.0 : raw / 10000.0);
}

double referenceHz(const std::vector<DisplayInfo> &displays) {
    for (const DisplayInfo &d : displays) {
        if (d.used && d.hz > 0.0)
            return d.hz;
    }
    for (const DisplayInfo &d : displays) {
        if (d.hz > 0.0)
            return d.hz;
    }
    return 0.0;
}

// --- NVIDIA ----------------------------------------------------------------------------

#ifdef CPLAY_HAVE_NVAPI
struct NvApi {
    HMODULE dll = nullptr;
    bool ready = false;
    QString error;

    using QueryInterface = void *(__cdecl *)(unsigned int);
    QueryInterface queryInterface = nullptr;

    decltype(&NvAPI_Initialize) initialize = nullptr;
    decltype(&NvAPI_GetErrorMessage) errorMessage = nullptr;
    decltype(&NvAPI_GSync_EnumSyncDevices) enumSyncDevices = nullptr;
    decltype(&NvAPI_GSync_QueryCapabilities) queryCapabilities = nullptr;
    decltype(&NvAPI_GSync_GetTopology) getTopology = nullptr;
    decltype(&NvAPI_GSync_GetControlParameters) getControlParameters = nullptr;
    decltype(&NvAPI_GSync_GetSyncStatus) getSyncStatus = nullptr;
    decltype(&NvAPI_GSync_GetStatusParameters) getStatusParameters = nullptr;
    decltype(&NvAPI_GPU_GetFullName) gpuFullName = nullptr;
    decltype(&NvAPI_DISP_GetDisplayIdByDisplayName) displayIdByName = nullptr;

    template <class F>
    F resolve(const char *name) {
        for (const NVAPI_INTERFACE_TABLE &entry : nvapi_interface_table) {
            if (std::strcmp(entry.func, name) == 0)
                return reinterpret_cast<F>(queryInterface(entry.id));
        }
        return nullptr;
    }

    QString message(NvAPI_Status status) {
        NvAPI_ShortString text{};
        if (errorMessage && errorMessage(status, text) == NVAPI_OK)
            return QString::fromLatin1(text);
        return QStringLiteral("NvAPI error %1").arg(static_cast<int>(status));
    }

    // Loads nvapi64.dll and initializes it; false (with error set) when unavailable.
    bool init() {
        dll = LoadLibraryW(L"nvapi64.dll");
        if (!dll) {
            error = tr("no NVIDIA driver (nvapi64.dll)");
            return false;
        }
        queryInterface = reinterpret_cast<QueryInterface>(GetProcAddress(dll, "nvapi_QueryInterface"));
        if (!queryInterface) {
            error = tr("nvapi64.dll without nvapi_QueryInterface");
            return false;
        }
        initialize = resolve<decltype(initialize)>("NvAPI_Initialize");
        errorMessage = resolve<decltype(errorMessage)>("NvAPI_GetErrorMessage");
        enumSyncDevices = resolve<decltype(enumSyncDevices)>("NvAPI_GSync_EnumSyncDevices");
        queryCapabilities = resolve<decltype(queryCapabilities)>("NvAPI_GSync_QueryCapabilities");
        getTopology = resolve<decltype(getTopology)>("NvAPI_GSync_GetTopology");
        getControlParameters = resolve<decltype(getControlParameters)>("NvAPI_GSync_GetControlParameters");
        getSyncStatus = resolve<decltype(getSyncStatus)>("NvAPI_GSync_GetSyncStatus");
        getStatusParameters = resolve<decltype(getStatusParameters)>("NvAPI_GSync_GetStatusParameters");
        gpuFullName = resolve<decltype(gpuFullName)>("NvAPI_GPU_GetFullName");
        displayIdByName = resolve<decltype(displayIdByName)>("NvAPI_DISP_GetDisplayIdByDisplayName");
        if (!initialize || !enumSyncDevices || !getTopology || !getSyncStatus) {
            error = tr("NVAPI without the sync functions");
            return false;
        }
        const NvAPI_Status status = initialize();
        if (status != NVAPI_OK) {
            error = message(status);
            return false;
        }
        ready = true;
        return true;
    }

    ~NvApi() {
        // NvAPI_Unload is optional; the driver DLL stays loaded for the process lifetime.
    }

    QVariantMap poll(std::vector<DisplayInfo> &displays) {
        QVariantMap result;
        result.insert(QStringLiteral("api"), ready);
        if (!ready) {
            result.insert(QStringLiteral("error"), error);
            return result;
        }
        NvGSyncDeviceHandle handles[NVAPI_MAX_GSYNC_DEVICES] = {};
        NvU32 count = 0;
        const NvAPI_Status status = enumSyncDevices(handles, &count);
        QVariantList boards;
        if (status != NVAPI_OK && status != NVAPI_NVIDIA_DEVICE_NOT_FOUND) {
            result.insert(QStringLiteral("error"), message(status));
            count = 0;
        }
        const double reference = referenceHz(displays);

        // Windows display name -> NVIDIA display id, to find each display in the topology.
        QHash<NvU32, size_t> displayById;
        if (displayIdByName) {
            for (size_t i = 0; i < displays.size(); ++i) {
                NvU32 id = 0;
                const QByteArray name = displays[i].device.toLatin1();
                if (displayIdByName(name.constData(), &id) == NVAPI_OK)
                    displayById.insert(id, i);
            }
        }

        for (NvU32 b = 0; b < count && b < NVAPI_MAX_GSYNC_DEVICES; ++b) {
            NvGSyncDeviceHandle h = handles[b];
            QVariantMap board;

            if (queryCapabilities) {
                NV_GSYNC_CAPABILITIES caps{};
                caps.version = NV_GSYNC_CAPABILITIES_VER;
                NvAPI_Status st = queryCapabilities(h, &caps);
                if (st != NVAPI_OK) {
                    caps = {};
                    caps.version = NV_GSYNC_CAPABILITIES_VER2;
                    st = queryCapabilities(h, &caps);
                }
                if (st == NVAPI_OK) {
                    board.insert(QStringLiteral("boardId"), QStringLiteral("0x%1").arg(caps.boardId, 0, 16));
                    board.insert(QStringLiteral("firmware"),
                                 QStringLiteral("%1.%2").arg(caps.revision).arg(caps.extendedRevision));
                }
            }

            if (getControlParameters) {
                NV_GSYNC_CONTROL_PARAMS ctrl{};
                ctrl.version = NV_GSYNC_CONTROL_PARAMS_VER;
                NvAPI_Status st = getControlParameters(h, &ctrl);
                if (st != NVAPI_OK) {
                    ctrl = {};
                    ctrl.version = NV_GSYNC_CONTROL_PARAMS_VER1;
                    st = getControlParameters(h, &ctrl);
                }
                if (st == NVAPI_OK) {
                    board.insert(QStringLiteral("source"), ctrl.source == NVAPI_GSYNC_SYNC_SOURCE_HOUSESYNC
                                                               ? QStringLiteral("house sync")
                                                               : QStringLiteral("vsync"));
                    board.insert(QStringLiteral("interval"), static_cast<int>(ctrl.interval));
                }
            }

            if (getStatusParameters) {
                NV_GSYNC_STATUS_PARAMS params{};
                params.version = NV_GSYNC_STATUS_PARAMS_VER;
                NvAPI_Status st = getStatusParameters(h, &params);
                if (st != NVAPI_OK) {
                    params = {};
                    params.version = NV_GSYNC_STATUS_PARAMS_VER1;
                    st = getStatusParameters(h, &params);
                }
                if (st == NVAPI_OK) {
                    board.insert(QStringLiteral("refreshRaw"), static_cast<qint64>(params.refreshRate));
                    board.insert(QStringLiteral("refreshHz"), scaledRefresh(params.refreshRate, reference));
                    board.insert(QStringLiteral("houseSync"), params.bHouseSync != 0);
                    board.insert(QStringLiteral("houseSyncHz"), static_cast<qint64>(params.houseSyncIncoming));
                    QVariantList rj45;
                    bool ethernet = false;
                    for (int p = 0; p < NVAPI_MAX_RJ45_PER_GSYNC; ++p) {
                        switch (params.RJ45_IO[p]) {
                        case NVAPI_GSYNC_RJ45_OUTPUT: rj45.append(QStringLiteral("output")); break;
                        case NVAPI_GSYNC_RJ45_INPUT: rj45.append(QStringLiteral("input")); break;
                        default: rj45.append(QStringLiteral("unused")); break;
                        }
                        ethernet = ethernet || params.RJ45_Ethernet[p] != 0;
                    }
                    board.insert(QStringLiteral("rj45"), rj45);
                    board.insert(QStringLiteral("rj45Ethernet"), ethernet);
                }
            }

            NvU32 gpuCount = 0, displayCount = 0;
            QVariantList gpus;
            if (getTopology(h, &gpuCount, nullptr, &displayCount, nullptr) == NVAPI_OK) {
                std::vector<NV_GSYNC_GPU> topoGpus(gpuCount);
                for (NV_GSYNC_GPU &g : topoGpus)
                    g.version = NV_GSYNC_GPU_VER;
                std::vector<NV_GSYNC_DISPLAY> topoDisplays(displayCount);
                for (NV_GSYNC_DISPLAY &d : topoDisplays)
                    d.version = NV_GSYNC_DISPLAY_VER;
                NvAPI_Status st = getTopology(h, &gpuCount, gpuCount ? topoGpus.data() : nullptr, &displayCount,
                                              displayCount ? topoDisplays.data() : nullptr);
                std::vector<NV_GSYNC_DISPLAY_V1> topoDisplaysV1;
                if (st != NVAPI_OK && displayCount > 0) {
                    // Older drivers know only the first display structure.
                    topoDisplaysV1.resize(displayCount);
                    for (NV_GSYNC_DISPLAY_V1 &d : topoDisplaysV1)
                        d.version = NV_GSYNC_DISPLAY_VER1;
                    // NVAPI tells the structures apart by their version field.
                    st = getTopology(h, &gpuCount, gpuCount ? topoGpus.data() : nullptr, &displayCount,
                                     reinterpret_cast<NV_GSYNC_DISPLAY *>(topoDisplaysV1.data()));
                }
                if (st == NVAPI_OK) {
                    for (NvU32 g = 0; g < gpuCount; ++g) {
                        QVariantMap gpu;
                        NvAPI_ShortString name{};
                        if (gpuFullName && gpuFullName(topoGpus[g].hPhysicalGpu, name) == NVAPI_OK)
                            gpu.insert(QStringLiteral("name"), QString::fromLatin1(name));
                        NV_GSYNC_STATUS sync{};
                        sync.version = NV_GSYNC_STATUS_VER;
                        if (getSyncStatus(h, topoGpus[g].hPhysicalGpu, &sync) == NVAPI_OK) {
                            gpu.insert(QStringLiteral("synced"), sync.bIsSynced != 0);
                            gpu.insert(QStringLiteral("stereoSynced"), sync.bIsStereoSynced != 0);
                            gpu.insert(QStringLiteral("signal"), sync.bIsSyncSignalAvailable != 0);
                        }
                        gpus.append(gpu);
                    }
                    auto state = [](NVAPI_GSYNC_DISPLAY_SYNC_STATE s) {
                        switch (s) {
                        case NVAPI_GSYNC_DISPLAY_SYNC_STATE_MASTER: return QStringLiteral("master");
                        case NVAPI_GSYNC_DISPLAY_SYNC_STATE_SLAVE: return QStringLiteral("slave");
                        default: return QStringLiteral("unsynced");
                        }
                    };
                    for (NvU32 d = 0; d < displayCount; ++d) {
                        const NvU32 id = topoDisplaysV1.empty() ? topoDisplays[d].displayId : topoDisplaysV1[d].displayId;
                        const auto s = topoDisplaysV1.empty() ? topoDisplays[d].syncState : topoDisplaysV1[d].syncState;
                        const auto it = displayById.constFind(id);
                        if (it != displayById.constEnd())
                            displays[it.value()].extra.insert(QStringLiteral("nvSync"), state(s));
                    }
                }
            }
            board.insert(QStringLiteral("gpus"), gpus);
            boards.append(board);
        }
        result.insert(QStringLiteral("boards"), boards);
        return result;
    }
};
#endif // CPLAY_HAVE_NVAPI

// --- AMD -------------------------------------------------------------------------------

void *__stdcall adlAlloc(int size) {
    return std::malloc(static_cast<size_t>(size));
}

struct Adl {
    HMODULE dll = nullptr;
    ADL_CONTEXT_HANDLE context = nullptr;
    bool ready = false;
    QString error;

    using MainControlCreate = int (*)(ADL_MAIN_MALLOC_CALLBACK, int, ADL_CONTEXT_HANDLE *);
    using MainControlDestroy = int (*)(ADL_CONTEXT_HANDLE);
    using NumberOfAdapters = int (*)(ADL_CONTEXT_HANDLE, int *);
    using AdapterInfoGet = int (*)(ADL_CONTEXT_HANDLE, LPAdapterInfo, int);
    using AdapterActive = int (*)(ADL_CONTEXT_HANDLE, int, int *);
    using DisplayInfoGet = int (*)(ADL_CONTEXT_HANDLE, int, int *, ADLDisplayInfo **, int);
    using NumGlSyncConnectors = int (*)(ADL_CONTEXT_HANDLE, int, int *);
    using GlSyncModuleDetect = int (*)(ADL_CONTEXT_HANDLE, int, int, ADLGLSyncModuleID *);
    using GlSyncModuleInfo = int (*)(ADL_CONTEXT_HANDLE, int, int, int *, int *, int *, int *, ADLGLSyncPortCaps **);
    using GlSyncGenlockConfig = int (*)(ADL_CONTEXT_HANDLE, int, int, int, ADLGLSyncGenlockConfig *);
    using GlSyncPortState = int (*)(ADL_CONTEXT_HANDLE, int, int, int, int, ADLGlSyncPortInfo *, int **);
    using DisplayGlSyncMode = int (*)(ADL_CONTEXT_HANDLE, int, int, ADLGlSyncMode *);

    MainControlDestroy destroy = nullptr;
    NumberOfAdapters numberOfAdapters = nullptr;
    AdapterInfoGet adapterInfo = nullptr;
    AdapterActive adapterActive = nullptr;
    DisplayInfoGet displayInfo = nullptr;
    NumGlSyncConnectors numConnectors = nullptr;
    GlSyncModuleDetect moduleDetect = nullptr;
    GlSyncModuleInfo moduleInfo = nullptr;
    GlSyncGenlockConfig genlockConfig = nullptr;
    GlSyncPortState portState = nullptr;
    DisplayGlSyncMode displayMode = nullptr;

    template <class F>
    F resolve(const char *name) {
        return reinterpret_cast<F>(GetProcAddress(dll, name));
    }

    bool init() {
        dll = LoadLibraryW(L"atiadlxx.dll");
        if (!dll) {
            error = tr("no AMD driver (atiadlxx.dll)");
            return false;
        }
        const auto create = resolve<MainControlCreate>("ADL2_Main_Control_Create");
        destroy = resolve<MainControlDestroy>("ADL2_Main_Control_Destroy");
        numberOfAdapters = resolve<NumberOfAdapters>("ADL2_Adapter_NumberOfAdapters_Get");
        adapterInfo = resolve<AdapterInfoGet>("ADL2_Adapter_AdapterInfo_Get");
        adapterActive = resolve<AdapterActive>("ADL2_Adapter_Active_Get");
        displayInfo = resolve<DisplayInfoGet>("ADL2_Display_DisplayInfo_Get");
        numConnectors = resolve<NumGlSyncConnectors>("ADL2_Workstation_AdapterNumOfGLSyncConnectors_Get");
        moduleDetect = resolve<GlSyncModuleDetect>("ADL2_Workstation_GLSyncModuleDetect_Get");
        moduleInfo = resolve<GlSyncModuleInfo>("ADL2_Workstation_GLSyncModuleInfo_Get");
        genlockConfig = resolve<GlSyncGenlockConfig>("ADL2_Workstation_GLSyncGenlockConfiguration_Get");
        portState = resolve<GlSyncPortState>("ADL2_Workstation_GLSyncPortState_Get");
        displayMode = resolve<DisplayGlSyncMode>("ADL2_Workstation_DisplayGLSyncMode_Get");
        if (!create || !numberOfAdapters || !adapterInfo) {
            error = tr("ADL without the adapter functions");
            return false;
        }
        if (create(adlAlloc, 1, &context) != ADL_OK) {
            error = tr("ADL could not be initialized");
            return false;
        }
        ready = true;
        return true;
    }

    ~Adl() {
        if (context && destroy)
            destroy(context);
        if (dll)
            FreeLibrary(dll);
    }

    static QString portTypeText(int type) {
        switch (type) {
        case ADL_GLSYNC_PORT_BNC: return QStringLiteral("BNC");
        case ADL_GLSYNC_PORT_RJ45PORT1: return QStringLiteral("RJ45 1");
        case ADL_GLSYNC_PORT_RJ45PORT2: return QStringLiteral("RJ45 2");
        default: return QStringLiteral("?");
        }
    }

    static QString portStateText(int state) {
        switch (state) {
        case ADL_GLSYNC_PORTSTATE_NOCABLE: return QStringLiteral("no cable");
        case ADL_GLSYNC_PORTSTATE_IDLE: return QStringLiteral("idle");
        case ADL_GLSYNC_PORTSTATE_INPUT: return QStringLiteral("input");
        case ADL_GLSYNC_PORTSTATE_OUTPUT: return QStringLiteral("output");
        default: return QStringLiteral("undefined");
        }
    }

    static QString sourceText(int source) {
        switch (source) {
        case ADL_GLSYNC_SIGNALSOURCE_FREERUN: return QStringLiteral("free run");
        case ADL_GLSYNC_SIGNALSOURCE_BNCPORT: return QStringLiteral("house sync (BNC)");
        case ADL_GLSYNC_SIGNALSOURCE_RJ45PORT1: return QStringLiteral("RJ45 1");
        case ADL_GLSYNC_SIGNALSOURCE_RJ45PORT2: return QStringLiteral("RJ45 2");
        case ADL_GLSYNC_SIGNALSOURCE_UNDEFINED: return QStringLiteral("undefined");
        default: return QStringLiteral("GPU port %1").arg(source);
        }
    }

    QVariantMap poll(std::vector<DisplayInfo> &displays) {
        QVariantMap result;
        result.insert(QStringLiteral("api"), ready);
        if (!ready) {
            result.insert(QStringLiteral("error"), error);
            return result;
        }
        int count = 0;
        if (numberOfAdapters(context, &count) != ADL_OK || count <= 0) {
            result.insert(QStringLiteral("modules"), QVariantList());
            return result;
        }
        std::vector<AdapterInfo> infos(static_cast<size_t>(count));
        for (AdapterInfo &info : infos)
            info.iSize = sizeof(AdapterInfo);
        if (adapterInfo(context, infos.data(), static_cast<int>(sizeof(AdapterInfo) * infos.size())) != ADL_OK) {
            result.insert(QStringLiteral("error"), tr("ADL adapter information not available"));
            return result;
        }

        const double reference = referenceHz(displays);
        QVariantList modules;
        QSet<int> busesDone;
        for (const AdapterInfo &info : infos) {
            if (info.iVendorID != 1002 && info.iVendorID != 0x1002)
                continue;
            const int index = info.iAdapterIndex;
            const QString gpuName = QString::fromLocal8Bit(info.strAdapterName);

            // GL-Sync modules: one set per physical GPU (ADL lists an adapter per output).
            if (numConnectors && moduleDetect && !busesDone.contains(info.iBusNumber)) {
                busesDone.insert(info.iBusNumber);
                int connectors = 0;
                if (numConnectors(context, index, &connectors) == ADL_OK) {
                    for (int c = 0; c < connectors; ++c) {
                        ADLGLSyncModuleID id{};
                        if (moduleDetect(context, index, c, &id) != ADL_OK || id.iModuleID == 0)
                            continue;
                        QVariantMap module;
                        module.insert(QStringLiteral("gpu"), gpuName);
                        module.insert(QStringLiteral("connector"), c);
                        module.insert(QStringLiteral("moduleId"), QStringLiteral("0x%1").arg(id.iModuleID, 0, 16));
                        module.insert(QStringLiteral("firmware"), QStringLiteral("%1/%2")
                                                                       .arg(id.iFWBootSectorVersion)
                                                                       .arg(id.iFWUserSectorVersion));
                        if (genlockConfig) {
                            ADLGLSyncGenlockConfig cfg{};
                            const int mask = ADL_GLSYNC_CONFIGMASK_SIGNALSOURCE | ADL_GLSYNC_CONFIGMASK_SAMPLERATE |
                                             ADL_GLSYNC_CONFIGMASK_SYNCDELAY | ADL_GLSYNC_CONFIGMASK_FRAMELOCKCNTL;
                            if (genlockConfig(context, index, c, mask, &cfg) == ADL_OK) {
                                module.insert(QStringLiteral("framelock"),
                                              (cfg.iFramelockCntlVector & ADL_GLSYNC_FRAMELOCKCNTL_ENABLE) != 0);
                                module.insert(QStringLiteral("source"), sourceText(cfg.iSignalSource));
                                module.insert(QStringLiteral("sampleRate"), cfg.iSampleRate);
                                module.insert(QStringLiteral("syncDelay"), cfg.iSyncDelay);
                            }
                        }
                        QVariantList ports;
                        int gpuPorts = 0, syncPorts = 0, maxDelay = 0, maxRate = 0;
                        ADLGLSyncPortCaps *caps = nullptr;
                        if (moduleInfo && portState &&
                            moduleInfo(context, index, c, &gpuPorts, &syncPorts, &maxDelay, &maxRate, &caps) == ADL_OK &&
                            caps) {
                            for (int p = 0; p < syncPorts; ++p) {
                                ADLGlSyncPortInfo port{};
                                int *leds = nullptr;
                                if (portState(context, index, c, caps[p].iPortType, caps[p].iNumOfLEDs, &port, &leds) ==
                                    ADL_OK) {
                                    QVariantMap entry;
                                    entry.insert(QStringLiteral("type"), portTypeText(port.iPortType));
                                    entry.insert(QStringLiteral("state"), portStateText(port.iPortState));
                                    // iFrequency is in mHz (60000 = 60 Hz).
                                    entry.insert(QStringLiteral("hz"), scaledRefresh(port.iFrequency, reference));
                                    ports.append(entry);
                                }
                                std::free(leds);
                            }
                        }
                        std::free(caps);
                        module.insert(QStringLiteral("ports"), ports);
                        modules.append(module);
                    }
                }
            }

            // GL-Sync (genlock) mode of the displays on this adapter.
            if (!displayInfo || !displayMode)
                continue;
            int active = 0;
            if (adapterActive && (adapterActive(context, index, &active) != ADL_OK || !active))
                continue;
            const QString device = QString::fromLocal8Bit(info.strDisplayName);
            int numDisplays = 0;
            ADLDisplayInfo *list = nullptr;
            if (displayInfo(context, index, &numDisplays, &list, 0) == ADL_OK && list) {
                for (int d = 0; d < numDisplays; ++d) {
                    const int wanted = ADL_DISPLAY_DISPLAYINFO_DISPLAYCONNECTED | ADL_DISPLAY_DISPLAYINFO_DISPLAYMAPPED;
                    if ((list[d].iDisplayInfoValue & wanted) != wanted ||
                        list[d].displayID.iDisplayLogicalAdapterIndex != index)
                        continue;
                    ADLGlSyncMode mode{};
                    if (displayMode(context, index, list[d].displayID.iDisplayLogicalIndex, &mode) != ADL_OK)
                        continue;
                    for (DisplayInfo &di : displays) {
                        if (di.device.compare(device, Qt::CaseInsensitive) != 0)
                            continue;
                        di.extra.insert(QStringLiteral("amdGenlock"), (mode.iControlVector & ADL_GLSYNC_MODECNTL_GENLOCK) != 0);
                        di.extra.insert(QStringLiteral("amdTimingServer"),
                                        (mode.iControlVector & ADL_GLSYNC_MODECNTL_TIMINGSERVER) != 0);
                        di.extra.insert(QStringLiteral("amdLocked"),
                                        (mode.iStatusVector & ADL_GLSYNC_MODECNTL_STATUS_GENLOCK) != 0);
                    }
                }
            }
            std::free(list);
        }
        result.insert(QStringLiteral("modules"), modules);
        return result;
    }
};

#endif // _WIN32

} // namespace

// ---------------------------------------------------------------------------------------
// DisplaySyncProbe
// ---------------------------------------------------------------------------------------

struct DisplaySyncProbe::Vendor {
#ifdef _WIN32
    bool initialized = false;
#ifdef CPLAY_HAVE_NVAPI
    NvApi nv;
#endif
    Adl amd;
#endif
};

DisplaySyncProbe::DisplaySyncProbe()
    : m_vendor(std::make_unique<Vendor>()) {
    m_thread = std::thread(guardedThread("display sync", [this] { run(); }));
}

DisplaySyncProbe::~DisplaySyncProbe() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable())
        m_thread.join();
}

void DisplaySyncProbe::setActive(bool active) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_active == active)
            return;
        m_active = active;
    }
    m_cv.notify_all();
}

void DisplaySyncProbe::setWindows(const std::vector<void *> &windows) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_windows = windows;
}

QVariantMap DisplaySyncProbe::snapshot() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_snapshot;
}

void DisplaySyncProbe::run() {
    std::unique_lock<std::mutex> lock(m_mutex);
    while (!m_stop) {
        if (!m_active) {
            m_cv.wait(lock, [this]() { return m_stop || m_active; });
            continue;
        }
        lock.unlock();
        QVariantMap result = collect();
        lock.lock();
        m_snapshot = std::move(result);
        m_cv.wait_for(lock, std::chrono::seconds(2), [this]() { return m_stop; });
    }
}

QVariantMap DisplaySyncProbe::collect() {
    QVariantMap result;
#ifdef _WIN32
    result.insert(QStringLiteral("platform"), QStringLiteral("windows"));
    Vendor &v = *m_vendor;
    if (!v.initialized) {
        v.initialized = true;
#ifdef CPLAY_HAVE_NVAPI
        v.nv.init();
#endif
        v.amd.init();
    }

    std::vector<void *> windows;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        windows = m_windows;
    }

    const std::vector<GpuInfo> gpus = collectGpus();
    std::vector<DisplayInfo> displays = collectDisplays(gpus);
    markWindows(displays, windows);

#ifdef CPLAY_HAVE_NVAPI
    const QVariantMap nv = v.nv.poll(displays);
#else
    QVariantMap nv;
    nv.insert(QStringLiteral("api"), false);
    nv.insert(QStringLiteral("error"), tr("not in this build (NVAPI needs MSVC)"));
#endif
    const QVariantMap amd = v.amd.poll(displays);

    QVariantList gpuList;
    QSet<QString> gpusListed; // DXGI can list one GPU several times (one adapter per LUID)
    for (const GpuInfo &gpu : gpus) {
        if (gpusListed.contains(gpu.name + gpu.driver))
            continue;
        gpusListed.insert(gpu.name + gpu.driver);
        QVariantMap m;
        m.insert(QStringLiteral("name"), gpu.name);
        m.insert(QStringLiteral("vendor"), gpu.vendor);
        m.insert(QStringLiteral("driver"), gpu.driver);
        m.insert(QStringLiteral("driverUser"), gpu.driverUser);
        gpuList.append(m);
    }
    QVariantList displayList;
    for (const DisplayInfo &d : displays) {
        QVariantMap m = d.extra;
        m.insert(QStringLiteral("device"), d.device);
        m.insert(QStringLiteral("monitor"), d.monitor);
        m.insert(QStringLiteral("gpu"), d.gpu);
        m.insert(QStringLiteral("width"), d.width);
        m.insert(QStringLiteral("height"), d.height);
        m.insert(QStringLiteral("signalWidth"), d.signalWidth);
        m.insert(QStringLiteral("signalHeight"), d.signalHeight);
        m.insert(QStringLiteral("hz"), d.hz);
        m.insert(QStringLiteral("primary"), d.primary);
        m.insert(QStringLiteral("used"), d.used);
        m.insert(QStringLiteral("covers"), d.covers);
        displayList.append(m);
    }
    result.insert(QStringLiteral("gpus"), gpuList);
    result.insert(QStringLiteral("displays"), displayList);
    result.insert(QStringLiteral("nv"), nv);
    result.insert(QStringLiteral("amd"), amd);
#else
    result.insert(QStringLiteral("platform"), QStringLiteral("other"));
#endif
    return result;
}

// ---------------------------------------------------------------------------------------
// DisplaySyncCheck (master)
// ---------------------------------------------------------------------------------------

namespace DisplaySyncCheck {

namespace {

int rank(const QString &severity) {
    if (severity == QLatin1String("error"))
        return 3;
    if (severity == QLatin1String("warn"))
        return 2;
    if (severity == QLatin1String("ok"))
        return 1;
    return 0;
}

// The most common value; ties go to the first one seen.
template <class T>
T majority(const QList<T> &values) {
    std::map<T, int> counts;
    QList<T> order;
    for (const T &v : values) {
        if (counts[v]++ == 0)
            order.append(v);
    }
    T best{};
    int bestCount = 0;
    for (const T &v : order) {
        if (counts[v] > bestCount) {
            best = v;
            bestCount = counts[v];
        }
    }
    return best;
}

QVariantList usedDisplays(const QVariantMap &display) {
    QVariantList used;
    for (const QVariant &v : display.value(QStringLiteral("displays")).toList()) {
        if (v.toMap().value(QStringLiteral("used")).toBool())
            used.append(v);
    }
    return used;
}

QString displayText(const QVariantMap &d) {
    const int w = d.value(QStringLiteral("signalWidth")).toInt() > 0 ? d.value(QStringLiteral("signalWidth")).toInt()
                                                                     : d.value(QStringLiteral("width")).toInt();
    const int h = d.value(QStringLiteral("signalHeight")).toInt() > 0 ? d.value(QStringLiteral("signalHeight")).toInt()
                                                                      : d.value(QStringLiteral("height")).toInt();
    return QStringLiteral("%1x%2 @ %3").arg(w).arg(h).arg(hzText(d.value(QStringLiteral("hz")).toDouble()));
}

// Refresh rates compare to the hundredth of a Hz: 59.94 and 60 differ, measurement noise not.
qint64 hzKey(double hz) {
    return std::llround(hz * 100.0);
}

bool hasSyncBoard(const QVariantMap &display) {
    return !display.value(QStringLiteral("nv")).toMap().value(QStringLiteral("boards")).toList().isEmpty() ||
           !display.value(QStringLiteral("amd")).toMap().value(QStringLiteral("modules")).toList().isEmpty();
}

} // namespace

QVariantMap evaluate(const QList<Input> &inputs) {
    // Cluster-wide values among the online nodes (not the master: it is not part of the
    // projection and normally has other displays).
    QList<qint64> rates;
    QList<QString> resolutions;
    QList<QString> drivers;
    QList<qint64> offsets;
    int nodesWithBoard = 0;
    int nodesReporting = 0;
    int timingServers = 0;
    QStringList timingServerNodes;
    bool anyBoard = false; // also counts the master, which may host the timing server
    for (const Input &in : inputs) {
        if (!in.online || in.display.isEmpty())
            continue;
        // Any display of any computer can be the timing server, also one C-Play does not use.
        for (const QVariant &v : in.display.value(QStringLiteral("displays")).toList()) {
            const QVariantMap d = v.toMap();
            if (d.value(QStringLiteral("nvSync")).toString() == QLatin1String("master") ||
                d.value(QStringLiteral("amdTimingServer")).toBool()) {
                ++timingServers;
                timingServerNodes.append(in.name);
            }
        }
        anyBoard = anyBoard || hasSyncBoard(in.display);
        if (in.isMaster)
            continue;
        ++nodesReporting;
        for (const QVariant &v : usedDisplays(in.display)) {
            const QVariantMap d = v.toMap();
            if (d.value(QStringLiteral("hz")).toDouble() > 0.0)
                rates.append(hzKey(d.value(QStringLiteral("hz")).toDouble()));
            resolutions.append(displayText(d).section(QLatin1Char(' '), 0, 0));
        }
        for (const QVariant &v : in.display.value(QStringLiteral("gpus")).toList()) {
            const QVariantMap g = v.toMap();
            if (g.value(QStringLiteral("vendor")).toString() == QLatin1String("NVIDIA") ||
                g.value(QStringLiteral("vendor")).toString() == QLatin1String("AMD")) {
                drivers.append(g.value(QStringLiteral("name")).toString() + QLatin1Char('|') +
                               g.value(QStringLiteral("driver")).toString());
                break;
            }
        }
        const QVariantMap swap = in.display.value(QStringLiteral("swap")).toMap();
        if (swap.value(QStringLiteral("barrier")).toBool() && swap.contains(QStringLiteral("offset")))
            offsets.append(swap.value(QStringLiteral("offset")).toLongLong());
        if (hasSyncBoard(in.display))
            ++nodesWithBoard;
    }
    const qint64 rateMajority = rates.isEmpty() ? 0 : majority(rates);
    const QString resolutionMajority = resolutions.isEmpty() ? QString() : majority(resolutions);
    const qint64 offsetMajority = offsets.isEmpty() ? 0 : majority(offsets);
    QHash<QString, QString> driverByGpu; // gpu name -> most common driver
    {
        QHash<QString, QList<QString>> byGpu;
        for (const QString &d : drivers)
            byGpu[d.section(QLatin1Char('|'), 0, 0)].append(d.section(QLatin1Char('|'), 1));
        for (auto it = byGpu.constBegin(); it != byGpu.constEnd(); ++it)
            driverByGpu.insert(it.key(), majority(it.value()));
    }

    QVariantList rows;
    QVariantList allIssues;
    QVariantMap offsetDiffers;
    int errors = 0;
    int warnings = 0;

    for (const Input &in : inputs) {
        QVariantMap row;
        row.insert(QStringLiteral("nodeId"), in.nodeId);
        row.insert(QStringLiteral("name"), in.name);
        row.insert(QStringLiteral("isMaster"), in.isMaster);
        row.insert(QStringLiteral("online"), in.online);
        QVariantList issues;
        QStringList tip;
        auto issue = [&](const QString &severity, const QString &text) {
            QVariantMap m;
            m.insert(QStringLiteral("severity"), severity);
            m.insert(QStringLiteral("text"), text);
            issues.append(m);
        };

        const QVariantMap &disp = in.display;
        if (!in.online) {
            row.insert(QStringLiteral("severity"), QStringLiteral("info"));
            row.insert(QStringLiteral("issues"), issues);
            rows.append(row);
            continue;
        }
        if (disp.isEmpty()) {
            if (!in.isMaster)
                issue(QStringLiteral("warn"), tr("No display data yet, or the node runs an older C-Play build."));
        } else if (disp.value(QStringLiteral("platform")).toString() != QLatin1String("windows")) {
            issue(QStringLiteral("info"), tr("Display and sync data is only read on Windows."));
        }

        // GPU and driver.
        QStringList gpuTexts, driverTexts;
        const QVariantList gpus = disp.value(QStringLiteral("gpus")).toList();
        const QVariantList used = usedDisplays(disp);
        QSet<QString> usedGpus;
        for (const QVariant &v : used)
            usedGpus.insert(v.toMap().value(QStringLiteral("gpu")).toString());
        for (const QVariant &v : gpus) {
            const QVariantMap g = v.toMap();
            const QString name = g.value(QStringLiteral("name")).toString();
            if (!usedGpus.isEmpty() && !usedGpus.contains(name))
                continue;
            const QString vendor = g.value(QStringLiteral("vendor")).toString();
            if (usedGpus.isEmpty() && vendor != QLatin1String("NVIDIA") && vendor != QLatin1String("AMD") &&
                vendor != QLatin1String("Intel"))
                continue; // virtual/remote display adapters
            gpuTexts.append(name);
            const QString user = g.value(QStringLiteral("driverUser")).toString();
            const QString driver = g.value(QStringLiteral("driver")).toString();
            driverTexts.append(user.isEmpty() ? driver : QStringLiteral("%1 (%2)").arg(user, driver));
            if (!in.isMaster && driverByGpu.contains(name) && driverByGpu.value(name) != driver)
                issue(QStringLiteral("warn"), tr("Driver %1 differs from most nodes with this GPU (%2).")
                                                  .arg(driver, driverByGpu.value(name)));
        }
        gpuTexts.removeDuplicates();
        driverTexts.removeDuplicates();
        row.insert(QStringLiteral("gpu"), gpuTexts.join(QStringLiteral(", ")));
        row.insert(QStringLiteral("driver"), driverTexts.join(QStringLiteral(", ")));

        // Displays.
        QStringList displayTexts;
        const QVariantList shown = used.isEmpty() ? disp.value(QStringLiteral("displays")).toList() : used;
        QSet<qint64> nodeRates;
        for (const QVariant &v : shown) {
            const QVariantMap d = v.toMap();
            displayTexts.append(displayText(d));
            const QString monitor = d.value(QStringLiteral("monitor")).toString();
            tip.append(tr("%1%2: desktop %3x%4, signal %5x%6 @ %7, GPU %8%9%10")
                           .arg(d.value(QStringLiteral("device")).toString(),
                                monitor.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(monitor))
                           .arg(d.value(QStringLiteral("width")).toInt())
                           .arg(d.value(QStringLiteral("height")).toInt())
                           .arg(d.value(QStringLiteral("signalWidth")).toInt())
                           .arg(d.value(QStringLiteral("signalHeight")).toInt())
                           .arg(hzText(d.value(QStringLiteral("hz")).toDouble()), d.value(QStringLiteral("gpu")).toString(),
                                d.value(QStringLiteral("used")).toBool()
                                    ? (d.value(QStringLiteral("covers")).toBool() ? tr(", C-Play window covers it")
                                                                                   : tr(", C-Play window on it"))
                                    : QString(),
                                d.contains(QStringLiteral("nvSync"))
                                    ? tr(", Quadro Sync: %1").arg(d.value(QStringLiteral("nvSync")).toString())
                                    : (d.contains(QStringLiteral("amdGenlock"))
                                           ? tr(", GL-Sync: genlock %1%2, %3")
                                                 .arg(d.value(QStringLiteral("amdGenlock")).toBool() ? tr("on") : tr("off"))
                                                 .arg(d.value(QStringLiteral("amdTimingServer")).toBool() ? tr(" (timing server)") : QString())
                                                 .arg(d.value(QStringLiteral("amdLocked")).toBool() ? tr("locked") : tr("not locked"))
                                           : QString())));
            if (in.isMaster)
                continue;
            const double hz = d.value(QStringLiteral("hz")).toDouble();
            if (hz > 0.0)
                nodeRates.insert(hzKey(hz));
            if (hz > 0.0 && rateMajority != 0 && hzKey(hz) != rateMajority)
                issue(QStringLiteral("error"), tr("%1 runs at %2, most nodes at %3.")
                                                   .arg(d.value(QStringLiteral("device")).toString(), hzText(hz),
                                                        hzText(rateMajority / 100.0)));
            const QString res = displayText(d).section(QLatin1Char(' '), 0, 0);
            if (!resolutionMajority.isEmpty() && res != resolutionMajority)
                issue(QStringLiteral("warn"), tr("%1 has resolution %2, most nodes %3.")
                                                  .arg(d.value(QStringLiteral("device")).toString(), res, resolutionMajority));
        }
        row.insert(QStringLiteral("displays"), displayTexts.join(QStringLiteral(", ")));
        if (!in.isMaster && !disp.isEmpty() && disp.value(QStringLiteral("platform")).toString() == QLatin1String("windows") &&
            used.isEmpty())
            issue(QStringLiteral("warn"), tr("No C-Play window was found on any display."));

        // Swap group / barrier and the frame counter.
        const QVariantMap swap = disp.value(QStringLiteral("swap")).toMap();
        QString swapText = in.isMaster ? QStringLiteral("-") : tr("not configured");
        QString frameText = QStringLiteral("-");
        if (!swap.isEmpty()) {
            const bool configured = swap.value(QStringLiteral("configured")).toBool();
            const bool joined = swap.value(QStringLiteral("joined")).toBool();
            const bool barrier = swap.value(QStringLiteral("barrier")).toBool();
            if (barrier)
                swapText = tr("barrier on");
            else if (joined)
                swapText = tr("joined, no barrier");
            else if (configured)
                swapText = tr("not joined");
            if (configured && !joined)
                issue(QStringLiteral("error"), tr("Swap lock is configured, but the node could not join the NVIDIA swap group (no frame lock hardware, or the driver refused)."));
            else if (joined && !barrier)
                issue(QStringLiteral("error"), tr("The node joined the swap group, but the swap barrier is not bound: its frames are not held together with the other nodes."));
            if (barrier && swap.contains(QStringLiteral("offset"))) {
                const qint64 offset = swap.value(QStringLiteral("offset")).toLongLong();
                frameText = QString::number(swap.value(QStringLiteral("hwFrame")).toLongLong());
                tip.append(tr("Frame lock counter %1 while showing master frame %2 (difference %3).")
                               .arg(swap.value(QStringLiteral("hwFrame")).toLongLong())
                               .arg(swap.value(QStringLiteral("masterFrame")).toLongLong())
                               .arg(offset));
                // Offsets are modulo 10000 (SGCT's sync frame number wraps there).
                qint64 distance = ((offset - offsetMajority) % 10000 + 10000) % 10000;
                if (distance > 5000)
                    distance -= 10000;
                const bool differs = offsets.size() > 1 && distance != 0;
                offsetDiffers.insert(QString::number(in.nodeId), differs);
                if (differs && in.offsetStreak >= 2)
                    issue(QStringLiteral("error"), tr("Shows the master's frames %1 refresh(es) %2 most nodes on the frame lock counter: the swap barrier does not hold this node in step.")
                                                       .arg(std::abs(distance))
                                                       .arg(distance > 0 ? tr("later than") : tr("earlier than")));
            }
        }
        row.insert(QStringLiteral("swap"), swapText);
        row.insert(QStringLiteral("frame"), frameText);

        // Sync boards.
        QStringList boardTexts;
        const QVariantMap nv = disp.value(QStringLiteral("nv")).toMap();
        for (const QVariant &bv : nv.value(QStringLiteral("boards")).toList()) {
            const QVariantMap board = bv.toMap();
            QString state = tr("synced");
            const double boardHz = board.value(QStringLiteral("refreshHz")).toDouble();
            for (const QVariant &gv : board.value(QStringLiteral("gpus")).toList()) {
                const QVariantMap g = gv.toMap();
                const QString gpu = g.value(QStringLiteral("name")).toString();
                if (g.contains(QStringLiteral("signal")) && !g.value(QStringLiteral("signal")).toBool()) {
                    state = tr("no signal");
                    issue(QStringLiteral("error"), tr("Quadro Sync: no sync signal at %1.").arg(gpu));
                } else if (g.contains(QStringLiteral("synced")) && !g.value(QStringLiteral("synced")).toBool()) {
                    state = tr("not synced");
                    issue(QStringLiteral("error"), tr("Quadro Sync: %1 is not frame locked.").arg(gpu));
                }
            }
            if (board.value(QStringLiteral("rj45Ethernet")).toBool())
                issue(QStringLiteral("error"), tr("Quadro Sync: an RJ45 port is connected to an Ethernet network, not to another sync board."));
            for (const QVariant &v : used) {
                const QVariantMap d = v.toMap();
                const double hz = d.value(QStringLiteral("hz")).toDouble();
                if (boardHz > 0.0 && hz > 0.0 && std::abs(boardHz - hz) > 0.02)
                    issue(QStringLiteral("error"), tr("Quadro Sync runs at %1 but %2 at %3.")
                                                       .arg(hzText(boardHz), d.value(QStringLiteral("device")).toString(), hzText(hz)));
                if (d.value(QStringLiteral("nvSync")).toString() == QLatin1String("unsynced"))
                    issue(QStringLiteral("error"), tr("Quadro Sync: %1 is not in the sync topology (unsynced).")
                                                       .arg(d.value(QStringLiteral("device")).toString()));
            }
            boardTexts.append(tr("Quadro Sync %1 @ %2").arg(state, hzText(boardHz)));
            tip.append(tr("Quadro Sync board %1, firmware %2: source %3, house sync %4, RJ45 %5, rate %6 (raw %7).")
                           .arg(board.value(QStringLiteral("boardId")).toString(), board.value(QStringLiteral("firmware")).toString(),
                                board.value(QStringLiteral("source")).toString(),
                                board.value(QStringLiteral("houseSync")).toBool()
                                    ? tr("%1 Hz").arg(board.value(QStringLiteral("houseSyncHz")).toLongLong())
                                    : tr("none"),
                                board.value(QStringLiteral("rj45")).toStringList().join(QStringLiteral("/")), hzText(boardHz))
                           .arg(board.value(QStringLiteral("refreshRaw")).toLongLong()));
        }
        const QVariantMap amd = disp.value(QStringLiteral("amd")).toMap();
        for (const QVariant &mv : amd.value(QStringLiteral("modules")).toList()) {
            const QVariantMap module = mv.toMap();
            QString state = module.value(QStringLiteral("framelock")).toBool() ? tr("frame lock on") : tr("frame lock off");
            if (module.contains(QStringLiteral("framelock")) && !module.value(QStringLiteral("framelock")).toBool())
                issue(QStringLiteral("error"), tr("GL-Sync: frame lock is off on %1.").arg(module.value(QStringLiteral("gpu")).toString()));
            bool anyCable = false;
            QStringList portTexts;
            for (const QVariant &pv : module.value(QStringLiteral("ports")).toList()) {
                const QVariantMap p = pv.toMap();
                const QString ps = p.value(QStringLiteral("state")).toString();
                anyCable = anyCable || ps == QLatin1String("input") || ps == QLatin1String("output");
                portTexts.append(QStringLiteral("%1 %2%3").arg(p.value(QStringLiteral("type")).toString(), ps,
                                                               p.value(QStringLiteral("hz")).toDouble() > 0.0
                                                                   ? QStringLiteral(" ") + hzText(p.value(QStringLiteral("hz")).toDouble())
                                                                   : QString()));
            }
            if (!module.value(QStringLiteral("ports")).toList().isEmpty() && !anyCable)
                issue(QStringLiteral("error"), tr("GL-Sync: no sync cable is connected to the module."));
            for (const QVariant &v : used) {
                const QVariantMap d = v.toMap();
                if (!d.contains(QStringLiteral("amdGenlock")))
                    continue;
                if (!d.value(QStringLiteral("amdGenlock")).toBool() && !d.value(QStringLiteral("amdTimingServer")).toBool())
                    issue(QStringLiteral("error"), tr("GL-Sync: %1 is not set to genlock.").arg(d.value(QStringLiteral("device")).toString()));
                else if (d.value(QStringLiteral("amdGenlock")).toBool() && !d.value(QStringLiteral("amdLocked")).toBool()) {
                    state = tr("not locked");
                    issue(QStringLiteral("error"), tr("GL-Sync: %1 is not locked to the sync signal.").arg(d.value(QStringLiteral("device")).toString()));
                }
            }
            boardTexts.append(tr("GL-Sync %1").arg(state));
            tip.append(tr("GL-Sync module %1 (firmware %2) on %3: source %4, sample rate %5, ports %6.")
                           .arg(module.value(QStringLiteral("moduleId")).toString(), module.value(QStringLiteral("firmware")).toString(),
                                module.value(QStringLiteral("gpu")).toString(), module.value(QStringLiteral("source")).toString())
                           .arg(module.value(QStringLiteral("sampleRate")).toInt())
                           .arg(portTexts.join(QStringLiteral(", "))));
        }
        if (boardTexts.isEmpty()) {
            boardTexts.append(tr("none"));
            if (!in.isMaster && !disp.isEmpty() && nodesWithBoard > 0)
                issue(QStringLiteral("warn"), tr("No sync board found, while %1 other node(s) have one.").arg(nodesWithBoard));
        }
        if (!nv.value(QStringLiteral("error")).toString().isEmpty())
            tip.append(tr("NVIDIA: %1").arg(nv.value(QStringLiteral("error")).toString()));
        if (!amd.value(QStringLiteral("error")).toString().isEmpty())
            tip.append(tr("AMD: %1").arg(amd.value(QStringLiteral("error")).toString()));
        row.insert(QStringLiteral("syncBoard"), boardTexts.join(QStringLiteral(", ")));

        // Severity and the list of issues.
        QString severity = QStringLiteral("ok");
        for (const QVariant &v : issues) {
            const QString s = v.toMap().value(QStringLiteral("severity")).toString();
            if (rank(s) > rank(severity))
                severity = s;
            if (s == QLatin1String("error"))
                ++errors;
            else if (s == QLatin1String("warn"))
                ++warnings;
            QVariantMap all = v.toMap();
            all.insert(QStringLiteral("nodeId"), in.nodeId);
            all.insert(QStringLiteral("node"), in.name);
            allIssues.append(all);
        }
        if (in.isMaster && issues.isEmpty())
            severity = QStringLiteral("info");
        row.insert(QStringLiteral("severity"), severity);
        row.insert(QStringLiteral("issues"), issues);
        row.insert(QStringLiteral("tip"), tip.join(QLatin1Char('\n')));
        rows.append(row);
    }

    // Frame lock needs exactly one timing server (house sync master) in the cluster.
    if (anyBoard) {
        QVariantMap m;
        m.insert(QStringLiteral("nodeId"), -2);
        m.insert(QStringLiteral("node"), tr("Cluster"));
        if (timingServers == 0) {
            m.insert(QStringLiteral("severity"), QStringLiteral("error"));
            m.insert(QStringLiteral("text"), tr("No display is the frame lock timing server (master): the nodes have no common sync source."));
            allIssues.append(m);
            ++errors;
        } else if (timingServers > 1) {
            m.insert(QStringLiteral("severity"), QStringLiteral("error"));
            m.insert(QStringLiteral("text"), tr("%1 displays are frame lock timing servers (%2): there must be one.")
                                                 .arg(timingServers)
                                                 .arg(timingServerNodes.join(QStringLiteral(", "))));
            allIssues.append(m);
            ++errors;
        }
    }

    QVariantMap result;
    result.insert(QStringLiteral("rows"), rows);
    result.insert(QStringLiteral("issues"), allIssues);
    result.insert(QStringLiteral("errors"), errors);
    result.insert(QStringLiteral("warnings"), warnings);
    result.insert(QStringLiteral("nodes"), nodesReporting);
    result.insert(QStringLiteral("offsetDiffers"), offsetDiffers);
    return result;
}

} // namespace DisplaySyncCheck
