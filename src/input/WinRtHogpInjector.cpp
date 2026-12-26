#include "input/WinRtHogpInjector.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>

namespace input {
namespace {

using winrt::guid;
using winrt::Windows::Devices::Bluetooth::BluetoothAdapter;
using winrt::Windows::Devices::Bluetooth::BluetoothError;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattCharacteristicProperties;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattLocalCharacteristic;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattLocalCharacteristicParameters;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattLocalDescriptorParameters;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattProtectionLevel;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattReadRequestedEventArgs;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattServiceProvider;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattServiceProviderAdvertisementStatusChangedEventArgs;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattServiceProviderAdvertisingParameters;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattWriteOption;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattWriteRequestedEventArgs;
using winrt::Windows::Devices::Radios::Radio;
using winrt::Windows::Devices::Radios::RadioKind;
using winrt::Windows::Devices::Radios::RadioState;
using winrt::Windows::Storage::Streams::DataReader;
using winrt::Windows::Storage::Streams::DataWriter;
using winrt::Windows::Storage::Streams::IBuffer;

constexpr guid kUuidHidService{0x00001812, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};
constexpr guid kUuidHidInfo{0x00002A4A, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};
constexpr guid kUuidReportMap{0x00002A4B, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};
constexpr guid kUuidControlPoint{0x00002A4C, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};
constexpr guid kUuidReport{0x00002A4D, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};
constexpr guid kUuidProtocolMode{0x00002A4E, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};
constexpr guid kUuidReportReference{0x00002908, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};

constexpr guid kUuidBatteryService{0x0000180F, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};
constexpr guid kUuidBatteryLevel{0x00002A19, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};

// HID Information: bcdHID=1.11 (0x0111 LE), bCountryCode=0, Flags=0x02 (NormallyConnectable)
const std::vector<uint8_t> kHidInfoBytes = {0x11, 0x01, 0x00, 0x02};

IBuffer makeBuffer(const uint8_t *data, size_t len) {
    DataWriter writer;
    if (len > 0) {
        writer.WriteBytes(winrt::array_view<const uint8_t>(data, data + len));
    }
    return writer.DetachBuffer();
}

std::vector<uint8_t> readBuffer(const IBuffer &buf) {
    if (!buf || buf.Length() == 0) {
        return {};
    }
    DataReader reader = DataReader::FromBuffer(buf);
    std::vector<uint8_t> out(buf.Length());
    reader.ReadBytes(winrt::array_view<uint8_t>(out.data(), out.data() + out.size()));
    return out;
}

const char *btErrorName(BluetoothError err) {
    switch (err) {
        case BluetoothError::Success: return "SUCCESS";
        case BluetoothError::RadioNotAvailable: return "RADIO_NOT_AVAILABLE";
        case BluetoothError::ResourceInUse: return "RESOURCE_IN_USE";
        case BluetoothError::DeviceNotConnected: return "DEVICE_NOT_CONNECTED";
        case BluetoothError::OtherError: return "OTHER_ERROR";
        case BluetoothError::DisabledByPolicy: return "DISABLED_BY_POLICY";
        case BluetoothError::NotSupported: return "NOT_SUPPORTED";
        case BluetoothError::DisabledByUser: return "DISABLED_BY_USER";
        case BluetoothError::ConsentRequired: return "CONSENT_REQUIRED";
        case BluetoothError::TransportNotSupported: return "TRANSPORT_NOT_SUPPORTED";
        default: return "UNKNOWN";
    }
}

void logMsg(bool verbose, const char *fmt, ...) {
    if (!verbose) return;
    va_list args;
    va_start(args, fmt);
    std::printf("[WinRtHogp] ");
    std::vprintf(fmt, args);
    std::printf("\n");
    std::fflush(stdout);
    va_end(args);
}

} // namespace

struct WinRtHogpInjector::Impl {
    GattServiceProvider hidProvider{nullptr};
    GattServiceProvider batteryProvider{nullptr};

    GattLocalCharacteristic hidInfoChar{nullptr};
    GattLocalCharacteristic reportMapChar{nullptr};
    GattLocalCharacteristic ctrlPointChar{nullptr};
    GattLocalCharacteristic protocolModeChar{nullptr};
    GattLocalCharacteristic mouseReportChar{nullptr};
    GattLocalCharacteristic keyboardReportChar{nullptr};
    GattLocalCharacteristic consumerReportChar{nullptr};
    GattLocalCharacteristic batteryChar{nullptr};

    std::atomic_uint8_t protocolMode{0x01}; // Report Protocol
    std::mutex reportMutex;
    std::array<uint8_t, 4> lastMouse{};
    std::array<uint8_t, 8> lastKeyboard{};
    std::array<uint8_t, 2> lastConsumer{};

    std::atomic_int mouseSubs{0};
    std::atomic_int keyboardSubs{0};
    std::atomic_int consumerSubs{0};
};

WinRtHogpInjector::WinRtHogpInjector(bool verboseLogging)
    : m_verbose(verboseLogging),
      m_impl(std::make_unique<Impl>()) {}

WinRtHogpInjector::~WinRtHogpInjector() {
    stop();
}

bool WinRtHogpInjector::start() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_running) {
            return m_startOk;
        }
        m_running = true;
        m_stopRequested = false;
        m_startComplete = false;
        m_startOk = false;
    }

    m_worker = std::thread(&WinRtHogpInjector::workerLoop, this);

    std::unique_lock<std::mutex> lock(m_mutex);
    m_cv.wait(lock, [this]() { return m_startComplete; });
    return m_startOk;
}

void WinRtHogpInjector::stop() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_running) {
            return;
        }
        m_stopRequested = true;
    }
    m_cv.notify_all();
    if (m_worker.joinable()) {
        m_worker.join();
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_running = false;
        m_eventQueue.clear();
        m_accumX = m_accumY = m_accumWheel = 0.0;
        m_mouseDirty = false;
        m_buttonEdgePending = false;
    }
    setStatus(false, "Stopped");
}

bool WinRtHogpInjector::isConnected() const {
    return m_connected.load();
}

std::string WinRtHogpInjector::statusText() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_statusText;
}

void WinRtHogpInjector::setSettings(const InputSettings &settings) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_settings = settings;
    m_settings.mouseCoalesceHz = std::clamp(m_settings.mouseCoalesceHz, 30, 125);
}

InputSettings WinRtHogpInjector::settings() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_settings;
}

void WinRtHogpInjector::setStatusCallback(StatusCallback cb) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_statusCb = std::move(cb);
}

void WinRtHogpInjector::setStatus(bool connected, const std::string &text) {
    m_connected.store(connected);
    StatusCallback cb;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_statusText = text;
        cb = m_statusCb;
    }
    if (cb) {
        cb(connected, text);
    }
}

void WinRtHogpInjector::queueMouseInput(double dx, double dy, double wheel, uint8_t buttons) {
    bool wakeNow = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const double sens = m_settings.mouseSensitivity;
        m_accumX += dx * sens;
        m_accumY += dy * sens;
        m_accumWheel += m_settings.naturalScroll ? -wheel : wheel;
        m_pendingButtons = buttons;
        if (buttons != m_lastSentButtons) {
            m_buttonEdgePending = true;
            wakeNow = true;
        }
        m_mouseDirty = true;
    }
    if (wakeNow) {
        m_cv.notify_all();
    }
}

void WinRtHogpInjector::sendMouseReport(const MouseReport &report) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_lastSentButtons = report.buttons;
        m_pendingButtons = report.buttons;
        if (m_eventQueue.size() < 256) {
            m_eventQueue.emplace_back(report);
        }
    }
    m_cv.notify_all();
}

void WinRtHogpInjector::sendKeyboardReport(const KeyboardReport &report) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_eventQueue.size() < 256) {
            m_eventQueue.emplace_back(report);
        }
    }
    m_cv.notify_all();
}

void WinRtHogpInjector::sendConsumerReport(const ConsumerReport &report) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_eventQueue.size() < 256) {
            m_eventQueue.emplace_back(report);
        }
    }
    m_cv.notify_all();
}

void WinRtHogpInjector::workerLoop() {
    bool initOk = false;
    std::string initErr;

    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);

        // Verify Bluetooth radio is ON.
        bool btRadioOn = false;
        auto radios = Radio::GetRadiosAsync().get();
        for (const auto &r : radios) {
            if (r.Kind() == RadioKind::Bluetooth) {
                btRadioOn = (r.State() == RadioState::On);
                logMsg(m_verbose, "Radio '%ls': state=%d", r.Name().c_str(), static_cast<int>(r.State()));
            }
        }
        if (!btRadioOn) {
            throw std::runtime_error("Bluetooth radio is turned off");
        }

        auto adapter = BluetoothAdapter::GetDefaultAsync().get();
        if (!adapter || !adapter.IsPeripheralRoleSupported()) {
            throw std::runtime_error("Bluetooth adapter does not support BLE Peripheral role");
        }
        logMsg(m_verbose, "Adapter %012llX (PeripheralRole=true, LESecureConn=%d)",
               static_cast<unsigned long long>(adapter.BluetoothAddress()),
               adapter.AreLowEnergySecureConnectionsSupported() ? 1 : 0);

        auto attachRead = [this](const GattLocalCharacteristic &ch, const char *name,
                                 std::function<std::vector<uint8_t>()> getter) {
            ch.ReadRequested([this, name, getter = std::move(getter)](
                                 const GattLocalCharacteristic &,
                                 const GattReadRequestedEventArgs &args) {
                auto deferral = args.GetDeferral();
                try {
                    auto req = args.GetRequestAsync().get();
                    if (req) {
                        auto full = getter();
                        const uint32_t offset = req.Offset();
                        const uint8_t *ptr = (offset <= full.size()) ? (full.data() + offset) : nullptr;
                        const size_t len = (offset <= full.size()) ? (full.size() - offset) : 0;
                        logMsg(m_verbose, "READ  %s offset=%u -> %zuB", name, offset, len);
                        req.RespondWithValue(makeBuffer(ptr, len));
                    }
                } catch (const winrt::hresult_error &e) {
                    logMsg(m_verbose, "READ  %s error 0x%08X", name, static_cast<unsigned>(e.code()));
                }
                deferral.Complete();
            });
        };

        auto createInputReportChar = [&](uint8_t reportId, const char *name) -> GattLocalCharacteristic {
            GattLocalCharacteristicParameters p;
            p.CharacteristicProperties(GattCharacteristicProperties::Read | GattCharacteristicProperties::Notify);
            p.ReadProtectionLevel(GattProtectionLevel::EncryptionRequired);
            auto res = m_impl->hidProvider.Service().CreateCharacteristicAsync(kUuidReport, p).get();
            logMsg(m_verbose, "char  %s (2A4D, ID=%u): %s", name, reportId, btErrorName(res.Error()));
            if (!res.Characteristic()) {
                throw std::runtime_error(std::string("Failed to create ") + name);
            }
            GattLocalDescriptorParameters dp;
            dp.ReadProtectionLevel(GattProtectionLevel::EncryptionRequired);
            const uint8_t refBytes[2] = {reportId, 0x01}; // Input report
            dp.StaticValue(makeBuffer(refBytes, 2));
            auto dres = res.Characteristic().CreateDescriptorAsync(kUuidReportReference, dp).get();
            logMsg(m_verbose, "  desc 2908 [%u, 1]: %s", reportId, btErrorName(dres.Error()));
            if (dres.Error() != BluetoothError::Success) {
                throw std::runtime_error(std::string("Failed to create 0x2908 for ") + name);
            }
            return res.Characteristic();
        };

        // 1. Battery Service (0x180F)
        auto batRes = GattServiceProvider::CreateAsync(kUuidBatteryService).get();
        logMsg(m_verbose, "svc   0x180F Battery: %s", btErrorName(batRes.Error()));
        if (batRes.ServiceProvider()) {
            m_impl->batteryProvider = batRes.ServiceProvider();
            GattLocalCharacteristicParameters bp;
            bp.CharacteristicProperties(GattCharacteristicProperties::Read | GattCharacteristicProperties::Notify);
            bp.ReadProtectionLevel(GattProtectionLevel::Plain);
            auto bc = m_impl->batteryProvider.Service().CreateCharacteristicAsync(kUuidBatteryLevel, bp).get();
            if (bc.Characteristic()) {
                m_impl->batteryChar = bc.Characteristic();
                attachRead(m_impl->batteryChar, "0x2A19 Battery", []() {
                    return std::vector<uint8_t>{100};
                });
            }
        }

        // 2. HID Service (0x1812)
        auto hidRes = GattServiceProvider::CreateAsync(kUuidHidService).get();
        logMsg(m_verbose, "svc   0x1812 HID: %s", btErrorName(hidRes.Error()));
        if (!hidRes.ServiceProvider()) {
            throw std::runtime_error(std::string("0x1812 CreateAsync failed: ") + btErrorName(hidRes.Error()));
        }
        m_impl->hidProvider = hidRes.ServiceProvider();

        // 0x2A4A HID Information
        {
            GattLocalCharacteristicParameters p;
            p.CharacteristicProperties(GattCharacteristicProperties::Read);
            p.ReadProtectionLevel(GattProtectionLevel::EncryptionRequired);
            auto r = m_impl->hidProvider.Service().CreateCharacteristicAsync(kUuidHidInfo, p).get();
            if (!r.Characteristic()) throw std::runtime_error("Failed to create 0x2A4A");
            m_impl->hidInfoChar = r.Characteristic();
            attachRead(m_impl->hidInfoChar, "0x2A4A HIDInfo", []() { return kHidInfoBytes; });
        }

        // 0x2A4B Composite Report Map
        {
            GattLocalCharacteristicParameters p;
            p.CharacteristicProperties(GattCharacteristicProperties::Read);
            p.ReadProtectionLevel(GattProtectionLevel::EncryptionRequired);
            auto r = m_impl->hidProvider.Service().CreateCharacteristicAsync(kUuidReportMap, p).get();
            if (!r.Characteristic()) throw std::runtime_error("Failed to create 0x2A4B");
            m_impl->reportMapChar = r.Characteristic();
            attachRead(m_impl->reportMapChar, "0x2A4B ReportMap", []() { return compositeHidReportMap(); });
            logMsg(m_verbose, "char  Composite ReportMap (2A4B): %zu bytes (ID 1=Mouse, ID 2=Keyboard, ID 3=Consumer)",
                   compositeHidReportMap().size());
        }

        // 0x2A4C HID Control Point
        {
            GattLocalCharacteristicParameters p;
            p.CharacteristicProperties(GattCharacteristicProperties::WriteWithoutResponse);
            p.WriteProtectionLevel(GattProtectionLevel::EncryptionRequired);
            auto r = m_impl->hidProvider.Service().CreateCharacteristicAsync(kUuidControlPoint, p).get();
            if (!r.Characteristic()) throw std::runtime_error("Failed to create 0x2A4C");
            m_impl->ctrlPointChar = r.Characteristic();
            m_impl->ctrlPointChar.WriteRequested([this](const GattLocalCharacteristic &,
                                                        const GattWriteRequestedEventArgs &args) {
                auto deferral = args.GetDeferral();
                try {
                    auto req = args.GetRequestAsync().get();
                    if (req) {
                        auto data = readBuffer(req.Value());
                        logMsg(m_verbose, "WRITE 0x2A4C ControlPoint: len=%zu val=0x%02X",
                               data.size(), data.empty() ? 0 : data[0]);
                        if (req.Option() == GattWriteOption::WriteWithResponse) req.Respond();
                    }
                } catch (...) {}
                deferral.Complete();
            });
        }

        // 0x2A4E Protocol Mode
        {
            GattLocalCharacteristicParameters p;
            p.CharacteristicProperties(GattCharacteristicProperties::Read |
                                       GattCharacteristicProperties::WriteWithoutResponse);
            p.ReadProtectionLevel(GattProtectionLevel::EncryptionRequired);
            p.WriteProtectionLevel(GattProtectionLevel::EncryptionRequired);
            auto r = m_impl->hidProvider.Service().CreateCharacteristicAsync(kUuidProtocolMode, p).get();
            if (!r.Characteristic()) throw std::runtime_error("Failed to create 0x2A4E");
            m_impl->protocolModeChar = r.Characteristic();
            attachRead(m_impl->protocolModeChar, "0x2A4E ProtocolMode", [this]() {
                return std::vector<uint8_t>{m_impl->protocolMode.load()};
            });
            m_impl->protocolModeChar.WriteRequested([this](const GattLocalCharacteristic &,
                                                           const GattWriteRequestedEventArgs &args) {
                auto deferral = args.GetDeferral();
                try {
                    auto req = args.GetRequestAsync().get();
                    if (req) {
                        auto data = readBuffer(req.Value());
                        if (!data.empty()) m_impl->protocolMode.store(data[0]);
                        logMsg(m_verbose, "WRITE 0x2A4E ProtocolMode: val=0x%02X",
                               data.empty() ? 0 : data[0]);
                        if (req.Option() == GattWriteOption::WriteWithResponse) req.Respond();
                    }
                } catch (...) {}
                deferral.Complete();
            });
        }

        // Three 0x2A4D Input Report characteristics (one per Report ID)
        m_impl->mouseReportChar = createInputReportChar(kReportIdMouse, "MouseReport");
        m_impl->keyboardReportChar = createInputReportChar(kReportIdKeyboard, "KeyboardReport");
        m_impl->consumerReportChar = createInputReportChar(kReportIdConsumer, "ConsumerReport");

        attachRead(m_impl->mouseReportChar, "0x2A4D Mouse", [this]() {
            std::lock_guard<std::mutex> lock(m_impl->reportMutex);
            return std::vector<uint8_t>(m_impl->lastMouse.begin(), m_impl->lastMouse.end());
        });
        attachRead(m_impl->keyboardReportChar, "0x2A4D Keyboard", [this]() {
            std::lock_guard<std::mutex> lock(m_impl->reportMutex);
            return std::vector<uint8_t>(m_impl->lastKeyboard.begin(), m_impl->lastKeyboard.end());
        });
        attachRead(m_impl->consumerReportChar, "0x2A4D Consumer", [this]() {
            std::lock_guard<std::mutex> lock(m_impl->reportMutex);
            return std::vector<uint8_t>(m_impl->lastConsumer.begin(), m_impl->lastConsumer.end());
        });

        auto updateConnectionStatus = [this]() {
            const int m = m_impl->mouseSubs.load();
            const int k = m_impl->keyboardSubs.load();
            const int c = m_impl->consumerSubs.load();
            char buf[128];
            std::snprintf(buf, sizeof(buf), "BLE subs: mouse=%d kbd=%d consumer=%d", m, k, c);
            setStatus((m > 0 || k > 0 || c > 0), buf);
        };

        auto wireSub = [this, updateConnectionStatus](const GattLocalCharacteristic &ch,
                                                      std::atomic_int &counter,
                                                      const char *name) {
            ch.SubscribedClientsChanged([this, &counter, name, updateConnectionStatus](
                                            const GattLocalCharacteristic &sender,
                                            const winrt::Windows::Foundation::IInspectable &) {
                const int count = static_cast<int>(sender.SubscribedClients().Size());
                counter.store(count);
                logMsg(m_verbose, "SUB   %s -> count=%d", name, count);
                updateConnectionStatus();
            });
        };

        wireSub(m_impl->mouseReportChar, m_impl->mouseSubs, "Mouse(ID1)");
        wireSub(m_impl->keyboardReportChar, m_impl->keyboardSubs, "Keyboard(ID2)");
        wireSub(m_impl->consumerReportChar, m_impl->consumerSubs, "Consumer(ID3)");

        m_impl->hidProvider.AdvertisementStatusChanged(
            [this](const GattServiceProvider &,
                   const GattServiceProviderAdvertisementStatusChangedEventArgs &args) {
                logMsg(m_verbose, "ADV   0x1812 status=%d err=%s",
                       static_cast<int>(args.Status()), btErrorName(args.Error()));
            });

        GattServiceProviderAdvertisingParameters adv;
        adv.IsDiscoverable(true);
        adv.IsConnectable(true);
        if (m_impl->batteryProvider) {
            m_impl->batteryProvider.StartAdvertising(adv);
        }
        m_impl->hidProvider.StartAdvertising(adv);

        setStatus(false, "Advertising BLE HID (waiting for iPhone)");
        initOk = true;
    } catch (const winrt::hresult_error &e) {
        char buf[192];
        std::snprintf(buf, sizeof(buf), "WinRT error 0x%08X: %ls",
                      static_cast<unsigned>(e.code()), e.message().c_str());
        initErr = buf;
    } catch (const std::exception &e) {
        initErr = e.what();
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_startOk = initOk;
        m_startComplete = true;
    }
    m_cv.notify_all();

    if (!initOk) {
        logMsg(m_verbose, "INIT FAILED: %s", initErr.c_str());
        setStatus(false, initErr);
        return;
    }

    auto notifyMouse = [this](const MouseReport &r) {
        auto bytes = r.toBytes();
        {
            std::lock_guard<std::mutex> lock(m_impl->reportMutex);
            m_impl->lastMouse = bytes;
        }
        if (m_impl->mouseSubs.load() <= 0) return;
        try {
            m_impl->mouseReportChar.NotifyValueAsync(makeBuffer(bytes.data(), bytes.size())).get();
        } catch (const winrt::hresult_error &e) {
            logMsg(m_verbose, "NOTIFY Mouse err 0x%08X", static_cast<unsigned>(e.code()));
        }
    };

    auto notifyKeyboard = [this](const KeyboardReport &r) {
        auto bytes = r.toBytes();
        {
            std::lock_guard<std::mutex> lock(m_impl->reportMutex);
            m_impl->lastKeyboard = bytes;
        }
        if (m_impl->keyboardSubs.load() <= 0) return;
        try {
            m_impl->keyboardReportChar.NotifyValueAsync(makeBuffer(bytes.data(), bytes.size())).get();
        } catch (const winrt::hresult_error &e) {
            logMsg(m_verbose, "NOTIFY Keyboard err 0x%08X", static_cast<unsigned>(e.code()));
        }
    };

    auto notifyConsumer = [this](const ConsumerReport &r) {
        auto bytes = r.toBytes();
        {
            std::lock_guard<std::mutex> lock(m_impl->reportMutex);
            m_impl->lastConsumer = bytes;
        }
        if (m_impl->consumerSubs.load() <= 0) return;
        try {
            m_impl->consumerReportChar.NotifyValueAsync(makeBuffer(bytes.data(), bytes.size())).get();
        } catch (const winrt::hresult_error &e) {
            logMsg(m_verbose, "NOTIFY Consumer err 0x%08X", static_cast<unsigned>(e.code()));
        }
    };

    // Main coalescing/dispatch loop (runs at m_settings.mouseCoalesceHz, default 90 Hz / ~11 ms).
    auto nextTick = std::chrono::steady_clock::now();
    while (true) {
        std::deque<ImmediateEvent> eventsToSend;
        std::vector<MouseReport> mouseToSend;
        std::chrono::microseconds interval(11111);

        {
            std::unique_lock<std::mutex> lock(m_mutex);
            const int hz = std::clamp(m_settings.mouseCoalesceHz, 30, 125);
            interval = std::chrono::microseconds(1000000 / hz);

            m_cv.wait_until(lock, nextTick, [this]() {
                return m_stopRequested || !m_eventQueue.empty() || m_buttonEdgePending;
            });

            if (m_stopRequested) {
                break;
            }

            if (!m_eventQueue.empty()) {
                eventsToSend.swap(m_eventQueue);
            }

            const auto now = std::chrono::steady_clock::now();
            const bool tickDue = (now >= nextTick);
            if (m_buttonEdgePending || (tickDue && m_mouseDirty)) {
                const int ix = std::clamp(static_cast<int>(std::trunc(m_accumX)), -127, 127);
                const int iy = std::clamp(static_cast<int>(std::trunc(m_accumY)), -127, 127);
                const int iw = std::clamp(static_cast<int>(std::trunc(m_accumWheel)), -127, 127);

                if (m_buttonEdgePending || ix != 0 || iy != 0 || iw != 0) {
                    m_accumX -= ix;
                    m_accumY -= iy;
                    m_accumWheel -= iw;
                    m_lastSentButtons = m_pendingButtons;
                    m_buttonEdgePending = false;
                    // Keep m_mouseDirty true if large remainder still needs to drain on the next tick.
                    m_mouseDirty = (std::fabs(m_accumX) >= 1.0 || std::fabs(m_accumY) >= 1.0 ||
                                    std::fabs(m_accumWheel) >= 1.0);
                    mouseToSend.push_back(MouseReport{
                        m_pendingButtons,
                        static_cast<int8_t>(ix),
                        static_cast<int8_t>(iy),
                        static_cast<int8_t>(iw),
                    });
                } else {
                    m_mouseDirty = false;
                }
            }
            if (tickDue) {
                nextTick = now + interval;
            }
        }

        // Send notifications outside the lock.
        for (const auto &ev : eventsToSend) {
            if (const auto *mr = std::get_if<MouseReport>(&ev)) {
                notifyMouse(*mr);
            } else if (const auto *kr = std::get_if<KeyboardReport>(&ev)) {
                notifyKeyboard(*kr);
            } else if (const auto *cr = std::get_if<ConsumerReport>(&ev)) {
                notifyConsumer(*cr);
            }
        }
        for (const auto &mr : mouseToSend) {
            notifyMouse(mr);
        }
    }

    try {
        if (m_impl->hidProvider) m_impl->hidProvider.StopAdvertising();
        if (m_impl->batteryProvider) m_impl->batteryProvider.StopAdvertising();
    } catch (...) {}

    m_impl->hidProvider = nullptr;
    m_impl->batteryProvider = nullptr;
    m_impl->hidInfoChar = nullptr;
    m_impl->reportMapChar = nullptr;
    m_impl->ctrlPointChar = nullptr;
    m_impl->protocolModeChar = nullptr;
    m_impl->mouseReportChar = nullptr;
    m_impl->keyboardReportChar = nullptr;
    m_impl->consumerReportChar = nullptr;
    m_impl->batteryChar = nullptr;
}

} // namespace input
