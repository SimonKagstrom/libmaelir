#include "ble_server_qt.hh"

#include <QCoreApplication>
#include <QLowEnergyAdvertisingData>
#include <QLowEnergyAdvertisingParameters>
#include <QLowEnergyCharacteristicData>
#include <QLowEnergyDescriptorData>
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
#include <QPermissions>
#endif
#include <QUuid>
#include <algorithm>

namespace
{

// hal::Uuid128 is little-endian (as in NimBLE), regardless of the host, while RFC 4122 is
// big-endian. QUuid::fromBytes can do this, but needs Qt 6.6
QBluetoothUuid
ToQtUuid(hal::Uuid128Span uuid)
{
    QByteArray big_endian(reinterpret_cast<const char*>(uuid.data()), uuid.size());
    std::ranges::reverse(big_endian);

    return QBluetoothUuid(QUuid::fromRfc4122(big_endian));
}

} // namespace

BleServerQt::BleServerQt(QString device_name)
    : m_device_name(std::move(device_name))
{
    m_service_data.setType(QLowEnergyServiceData::ServiceTypePrimary);
}

ListenerCookie
BleServerQt::AttachConnectionListener(std::function<void(bool connected)> cb)
{
    m_on_connection_changed = std::move(cb);

    return ListenerCookie([this]() { m_on_connection_changed = [](bool) {}; });
}

void
BleServerQt::SetServiceUuid128(hal::Uuid128Span service_uuid)
{
    m_service_data.setUuid(ToQtUuid(service_uuid));
}

void
BleServerQt::AddWriteGattCharacteristics(hal::Uuid128Span uuid,
                                         std::function<void(std::span<const uint8_t>)> data_cb)
{
    QLowEnergyCharacteristicData data;

    data.setUuid(ToQtUuid(uuid));
    data.setProperties(QLowEnergyCharacteristic::Write | QLowEnergyCharacteristic::WriteNoResponse);
    data.setValueLength(0, 512);
    m_service_data.addCharacteristic(data);

    m_write_characteristics.push_back({ToQtUuid(uuid), std::move(data_cb)});
}

void
BleServerQt::AddNotifyGattCharacteristics(hal::Uuid128Span uuid)
{
    QLowEnergyCharacteristicData data;

    data.setUuid(ToQtUuid(uuid));
    data.setProperties(QLowEnergyCharacteristic::Notify);
    data.setValueLength(0, 512);
#ifndef Q_OS_DARWIN
    // CoreBluetooth adds this by itself
    data.addDescriptor(QLowEnergyDescriptorData(
        QBluetoothUuid::DescriptorType::ClientCharacteristicConfiguration, QByteArray(2, 0)));
#endif
    m_service_data.addCharacteristic(data);
}

bool
BleServerQt::Notify(hal::Uuid128Span uuid, std::span<const uint8_t> data)
{
    if (!m_connected)
    {
        return false;
    }

    auto bytes = QByteArray(reinterpret_cast<const char*>(data.data()), data.size());
    QMetaObject::invokeMethod(
        this,
        [this, qt_uuid = ToQtUuid(uuid), bytes]() { SendNotification(qt_uuid, bytes); },
        Qt::QueuedConnection);

    return true;
}

void
BleServerQt::Start(IEventNotifier& notifier)
{
    // Before the setup, which is what produces events
    m_notifier = &notifier;

    // Called from the BLE handler thread, but Qt Bluetooth must be setup in the GUI thread
    QMetaObject::invokeMethod(
        this, [this]() { RequestPermissionAndSetup(); }, Qt::QueuedConnection);
}

void
BleServerQt::SetEnabled(bool enabled)
{
    // After the setup in Start(), since both are queued
    QMetaObject::invokeMethod(
        this, [this, enabled]() { ApplyEnabled(enabled); }, Qt::QueuedConnection);
}

std::optional<milliseconds>
BleServerQt::PollEvents()
{
    std::deque<Event> events;
    {
        std::scoped_lock lock(m_event_mutex);
        events.swap(m_events);
    }

    for (const auto& event : events)
    {
        if (event.connected)
        {
            m_on_connection_changed(*event.connected);
            continue;
        }

        for (const auto& characteristic : m_write_characteristics)
        {
            if (characteristic.uuid == event.uuid)
            {
                characteristic.cb({reinterpret_cast<const uint8_t*>(event.data.constData()),
                                   static_cast<size_t>(event.data.size())});
            }
        }
    }

    // PushEvent notifies instead
    return std::nullopt;
}

void
BleServerQt::RequestPermissionAndSetup()
{
// Needed for MacOS, but let e.g., Ubuntu 24.04 still be able to compile the code
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    QBluetoothPermission permission;
    permission.setCommunicationModes(QBluetoothPermission::Access |
                                     QBluetoothPermission::Advertise);

    switch (qApp->checkPermission(permission))
    {
    case Qt::PermissionStatus::Undetermined:
        qApp->requestPermission(
            permission, this, [this](const QPermission&) { RequestPermissionAndSetup(); });
        break;
    case Qt::PermissionStatus::Denied:
        qWarning("BLE: Bluetooth permission denied");
        break;
    case Qt::PermissionStatus::Granted:
        SetupPeripheral();
        break;
    }
#else
    SetupPeripheral();
#endif
}

void
BleServerQt::SetupPeripheral()
{
    m_controller = QLowEnergyController::createPeripheral(this);

    // The connected signal isn't emitted for peripherals with BlueZ
    connect(m_controller,
            &QLowEnergyController::stateChanged,
            this,
            [this](QLowEnergyController::ControllerState state) {
                if (state != QLowEnergyController::ConnectedState)
                {
                    return;
                }

                qInfo("BLE: Connected");
                if (!m_enabled)
                {
                    // Connected while advertising was being stopped. Queued, since Qt deletes the
                    // characteristic, which can be the caller here
                    QMetaObject::invokeMethod(
                        this,
                        [this]() {
                            if (!m_enabled)
                            {
                                m_controller->disconnectFromDevice();
                            }
                        },
                        Qt::QueuedConnection);
                    return;
                }
                m_connected = true;
                PushEvent({true, {}, {}});
            });
    connect(m_controller, &QLowEnergyController::disconnected, this, [this]() {
        qInfo("BLE: Disconnected");
        if (m_connected)
        {
            m_connected = false;
            PushEvent({false, {}, {}});
        }
        if (m_enabled)
        {
            StartAdvertising();
        }
    });
    connect(m_controller,
            &QLowEnergyController::errorOccurred,
            this,
            [this](QLowEnergyController::Error error) {
                qWarning("BLE: Controller error %d: %s",
                         static_cast<int>(error),
                         qPrintable(m_controller->errorString()));
            });

    if (m_enabled)
    {
        StartAdvertising();
    }
}

bool
BleServerQt::AddService()
{
    // Invalidated by Qt on disconnection (with BlueZ), and must then be added again
    if (m_service != nullptr && m_service->state() != QLowEnergyService::InvalidService)
    {
        return true;
    }

    if (m_service != nullptr)
    {
        m_service->deleteLater();
    }
    m_service = m_controller->addService(m_service_data, this);
    if (m_service == nullptr)
    {
        qWarning("BLE: Failed to add service");
        return false;
    }

    connect(m_service,
            &QLowEnergyService::characteristicChanged,
            this,
            [this](const QLowEnergyCharacteristic& characteristic, const QByteArray& value) {
                // Our own notifications also end up here
                if (characteristic.properties() & QLowEnergyCharacteristic::Notify)
                {
                    return;
                }
                PushEvent({std::nullopt, characteristic.uuid(), value});
            });

    return true;
}

void
BleServerQt::ApplyEnabled(bool enabled)
{
    if (enabled == m_enabled)
    {
        return;
    }

    m_enabled = enabled;
    qInfo("BLE: %s", enabled ? "Enabled" : "Disabled");
    // Not set up yet (or failed), which then advertises if enabled
    if (m_controller == nullptr)
    {
        return;
    }

    switch (m_controller->state())
    {
    case QLowEnergyController::AdvertisingState:
        if (!enabled)
        {
            m_controller->stopAdvertising();
        }
        break;
    case QLowEnergyController::ConnectedState:
        if (!enabled)
        {
            // Reported, and advertising restarted if enabled again, when disconnected
            m_controller->disconnectFromDevice();
        }
        break;
    case QLowEnergyController::UnconnectedState:
        if (enabled)
        {
            StartAdvertising();
        }
        break;
    default:
        break;
    }
}

void
BleServerQt::StartAdvertising()
{
    if (!AddService())
    {
        return;
    }

    // A 128-bit UUID and the name don't both fit in the advertising data. Gadgetbridge
    // identifies the device by name, so that's the important part.
    QLowEnergyAdvertisingData advertising;
    advertising.setDiscoverability(QLowEnergyAdvertisingData::DiscoverabilityGeneral);
    advertising.setIncludePowerLevel(false);
    advertising.setLocalName(m_device_name);

    QLowEnergyAdvertisingData scan_response;
#ifndef Q_OS_DARWIN
    // CoreBluetooth ignores the scan response and puts everything in the advertising data.
    // It then drops the local name in favour of the UUID, and the computer name is shown.
    scan_response.setServices({m_service_data.uuid()});
#endif

    m_controller->startAdvertising(QLowEnergyAdvertisingParameters(), advertising, scan_response);
    qInfo("BLE: Advertising as '%s', service %s",
          qPrintable(m_device_name),
          qPrintable(m_service_data.uuid().toString()));
}

void
BleServerQt::SendNotification(const QBluetoothUuid& uuid, const QByteArray& data)
{
    if (m_service == nullptr)
    {
        return;
    }

    auto characteristic = m_service->characteristic(uuid);
    if (!characteristic.isValid())
    {
        qWarning("BLE: Notify on unknown characteristic %s", qPrintable(uuid.toString()));
        return;
    }

    // ATT notifications carry MTU - 3 bytes of payload
    const auto chunk_size = std::max(m_controller->mtu() - 3, 20);
    for (qsizetype offset = 0; offset < data.size(); offset += chunk_size)
    {
        m_service->writeCharacteristic(characteristic, data.mid(offset, chunk_size));
    }
}

void
BleServerQt::PushEvent(Event event)
{
    {
        std::scoped_lock lock(m_event_mutex);

        m_events.push_back(std::move(event));
    }

    if (auto notifier = m_notifier.load())
    {
        notifier->Notify();
    }
}
