#include "ble_server_zephyr.hh"

#include "debug_assert.hh"

#include <algorithm>
#include <array>
#include <cstdio>
#include <mutex>
#include <ranges>
#include <zephyr/bluetooth/bluetooth.h>

namespace
{

// The macros (BT_UUID_GATT_PRIMARY etc.) use compound literals, which C++ doesn't allow
const bt_uuid_16 kPrimaryServiceUuid {{BT_UUID_TYPE_16}, BT_UUID_GATT_PRIMARY_VAL};
const bt_uuid_16 kCharacteristicUuid {{BT_UUID_TYPE_16}, BT_UUID_GATT_CHRC_VAL};
const bt_uuid_16 kCccUuid {{BT_UUID_TYPE_16}, BT_UUID_GATT_CCC_VAL};

// As Espruino, to be quick to find for a while after advertising starts (at boot, on a disconnect
// and when enabled again, e.g., after standby mode)
constexpr auto kFastAdvertisingIntervalMs = 375;
constexpr auto kFastAdvertisingTime = 30s;
// Then slower, since each advertising event wakes the CPU about 10 times. One of Apple's
// recommended intervals (Accessory Design Guidelines), so iPhones find it too
constexpr auto kSlowAdvertisingIntervalMs = 1285;
// If switching to the slow advertising fails, since nothing else would restart it
constexpr auto kAdvertisingRetryTime = 1s;

// The advertising data is 31 bytes, of which the flags take 3 and the name header 2
constexpr auto kMaxAdvertisedNameLength = 26u;

BleServerZephyr* g_instance;

bt_uuid_128
ToZephyrUuid(hal::Uuid128Span uuid)
{
    // Both are little-endian
    bt_uuid_128 out {};

    out.uuid.type = BT_UUID_TYPE_128;
    std::ranges::copy(uuid, out.val);

    return out;
}

bt_gatt_attr
MakeAttribute(const bt_uuid* uuid,
              uint16_t permissions,
              bt_gatt_attr_read_func_t read,
              bt_gatt_attr_write_func_t write,
              const void* user_data)
{
    bt_gatt_attr attr {};

    attr.uuid = uuid;
    attr.read = read;
    attr.write = write;
    attr.user_data = const_cast<void*>(user_data);
    attr.perm = permissions;

    return attr;
}

} // namespace

BleServerZephyr::BleServerZephyr(std::string device_name)
    : m_device_name(std::move(device_name))
{
    debug_assert(g_instance == nullptr && "only one BleServerZephyr is supported");
    g_instance = this;
}

ListenerCookie
BleServerZephyr::AttachConnectionListener(std::function<void(bool connected)> cb)
{
    m_on_connection_changed = std::move(cb);

    return ListenerCookie([this]() { m_on_connection_changed = [](bool) { /* NOP */ }; });
}

void
BleServerZephyr::SetServiceUuid128(hal::Uuid128Span service_uuid)
{
    m_service_uuid = ToZephyrUuid(service_uuid);
}

void
BleServerZephyr::AddWriteGattCharacteristics(hal::Uuid128Span uuid,
                                             std::function<void(std::span<const uint8_t>)> data_cb)
{
    debug_assert(m_attributes.empty() && "characteristics must be added before Start()");

    auto& characteristic = m_characteristics.emplace_back();
    characteristic.uuid = ToZephyrUuid(uuid);
    characteristic.declaration.properties = BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP;
    characteristic.on_write = std::move(data_cb);
}

void
BleServerZephyr::AddNotifyGattCharacteristics(hal::Uuid128Span uuid)
{
    debug_assert(m_attributes.empty() && "characteristics must be added before Start()");

    auto& characteristic = m_characteristics.emplace_back();
    characteristic.uuid = ToZephyrUuid(uuid);
    characteristic.declaration.properties = BT_GATT_CHRC_NOTIFY;
    characteristic.ccc.cfg_changed = OnCccChanged;
    characteristic.notify = true;
}

bool
BleServerZephyr::Notify(hal::Uuid128Span uuid, std::span<const uint8_t> data)
{
    if (m_conn == nullptr)
    {
        return false;
    }

    const auto zephyr_uuid = ToZephyrUuid(uuid);
    auto it = std::ranges::find_if(m_characteristics, [&zephyr_uuid](const auto& c) {
        return c.notify && bt_uuid_cmp(&c.uuid.uuid, &zephyr_uuid.uuid) == 0;
    });
    if (it == m_characteristics.end() || it->value_attribute == nullptr)
    {
        return false;
    }

    while (!data.empty())
    {
        // Can change during the connection, so not cached
        auto max_size = bt_att_get_max_notify_size(m_conn, BT_ATT_CHAN_OPT_NONE);
        if (max_size <= 0)
        {
            return false;
        }

        auto chunk = data.first(std::min(data.size(), static_cast<size_t>(max_size)));
        // Blocks until there is a buffer, i.e., paced by the peer
        if (bt_gatt_notify(m_conn, it->value_attribute, chunk.data(), chunk.size()) != 0)
        {
            return false;
        }
        data = data.subspan(chunk.size());
    }

    return true;
}

void
BleServerZephyr::Start(IEventNotifier& notifier)
{
    // Before the host is enabled, which is what produces events
    m_notifier = &notifier;

    m_connection_callbacks.connected = OnConnected;
    m_connection_callbacks.disconnected = OnDisconnected;
    m_connection_callbacks.recycled = OnRecycled;
    bt_conn_cb_register(&m_connection_callbacks);

    if (auto err = bt_enable(nullptr); err != 0)
    {
        printf("BLE: bt_enable failed: %d\n", err);
        return;
    }
    m_started = true;

    if (auto err = bt_set_name(m_device_name.c_str()); err != 0)
    {
        printf("BLE: bt_set_name failed: %d\n", err);
    }

    RegisterService();
    UpdateAdvertising();
}

void
BleServerZephyr::SetEnabled(bool enabled)
{
    if (enabled == m_enabled)
    {
        return;
    }

    m_enabled = enabled;
    printf("BLE: %s\n", enabled ? "Enabled" : "Disabled");
    if (!m_started)
    {
        return;
    }

    UpdateAdvertising();
    if (!enabled)
    {
        // Reported when the disconnected event arrives
        for (auto conn : m_connections)
        {
            bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        }
    }
}

void
BleServerZephyr::SetExtraConnectionAllowed(bool allowed)
{
    // Context: Probably another thread
    m_extra_connection_allowed = allowed;
    PushEvent({.type = Event::Type::kExtraConnectionChanged});
}

const std::string&
BleServerZephyr::GetDeviceName() const
{
    return m_device_name;
}

std::string
BleServerZephyr::GetAddress() const
{
    // Context: Probably another thread
    bt_addr_le_t address {};
    size_t count = 1;
    bt_id_get(&address, &count);

    // Without the type, which bt_addr_le_to_str adds
    std::array<char, BT_ADDR_STR_LEN> address_string {};
    bt_addr_to_str(&address.a, address_string.data(), address_string.size());

    return address_string.data();
}

std::optional<milliseconds>
BleServerZephyr::PollEvents()
{
    std::vector<Event> events;
    {
        std::scoped_lock lock(m_event_mutex);
        events.swap(m_events);
    }

    for (auto& event : events)
    {
        switch (event.type)
        {
        case Event::Type::kConnected:
            m_connections.push_back(event.conn);
            // Advertising stops on a connection
            m_advertising = false;
            m_fast_advertising_start = std::nullopt;
            if (!m_enabled)
            {
                // Connected while advertising was being stopped
                bt_conn_disconnect(event.conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
                break;
            }
            // Already subscribed if restored from a bond, or without notify characteristics
            SelectPeer();
            // For the extra connection
            UpdateAdvertising();
            break;

        case Event::Type::kSubscriptionChanged:
            SelectPeer();
            break;

        case Event::Type::kDisconnected:
            if (std::erase(m_connections, event.conn) == 0)
            {
                break;
            }
            if (event.conn == m_conn)
            {
                m_conn = nullptr;
                ReportConnection(false);
            }
            if (m_connections.empty())
            {
                // Started again, fast, when recycled
                StopAdvertising();
            }
            // Recycles the connection object, after which advertising can be restarted
            bt_conn_unref(event.conn);
            break;

        case Event::Type::kRecycled:
            UpdateAdvertising();
            break;

        case Event::Type::kExtraConnectionChanged:
            HandleExtraConnectionChanged();
            break;

        case Event::Type::kData:
            event.characteristic->on_write(event.data);
            break;
        }
    }

    // PushEvent notifies of events instead, so this is only for the advertising
    return SlowDownAdvertising();
}

void
BleServerZephyr::HandleExtraConnectionChanged()
{
    if (m_extra_connection_allowed)
    {
        // Restarted below with the fast advertising, to be quick to find
        StopAdvertising();
    }
    else if (m_conn)
    {
        for (auto conn : m_connections)
        {
            if (conn != m_conn)
            {
                bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
            }
        }
    }

    UpdateAdvertising();
}

bool
BleServerZephyr::ShouldAdvertise() const
{
    const size_t max_connections = m_extra_connection_allowed ? 2 : 1;

    return m_enabled && m_connections.size() < max_connections;
}

void
BleServerZephyr::UpdateAdvertising()
{
    if (!ShouldAdvertise())
    {
        StopAdvertising();
    }
    else if (!m_advertising)
    {
        // Fails if the last connection isn't recycled yet, and is then retried when it is
        StartAdvertising();
    }
}

std::optional<milliseconds>
BleServerZephyr::SlowDownAdvertising()
{
    if (!m_fast_advertising_start || !ShouldAdvertise())
    {
        m_fast_advertising_start = std::nullopt;
        return std::nullopt;
    }

    const auto elapsed = os::GetTimeStamp() - *m_fast_advertising_start;
    if (elapsed < kFastAdvertisingTime)
    {
        return kFastAdvertisingTime - elapsed;
    }

    // Restarted, since the interval can't be changed while advertising
    StopAdvertising();
    if (!StartAdvertising(false))
    {
        // Retried as if the fast advertising had just ended
        m_fast_advertising_start = os::GetTimeStamp() - kFastAdvertisingTime;
        return kAdvertisingRetryTime;
    }

    return std::nullopt;
}

bool
BleServerZephyr::IsSubscribed(bt_conn* conn) const
{
    auto notify_characteristics =
        m_characteristics | std::views::filter([](const auto& c) { return c.notify; });

    return std::ranges::empty(notify_characteristics) ||
           std::ranges::any_of(notify_characteristics, [conn](const auto& c) {
               return bt_gatt_is_subscribed(conn, c.value_attribute, BT_GATT_CCC_NOTIFY);
           });
}

void
BleServerZephyr::SelectPeer()
{
    if (!m_enabled || m_conn)
    {
        return;
    }

    auto it =
        std::ranges::find_if(m_connections, [this](auto conn) { return IsSubscribed(conn); });
    if (it != m_connections.end())
    {
        m_conn = *it;
        ReportConnection(true);
    }
}

void
BleServerZephyr::ReportConnection(bool connected)
{
    if (connected == m_connection_reported)
    {
        return;
    }

    m_connection_reported = connected;
    m_on_connection_changed(connected);
}

void
BleServerZephyr::OnConnected(bt_conn* conn, uint8_t err)
{
    if (err != 0)
    {
        printf("BLE: Connection failed: 0x%02x\n", err);
        return;
    }

    printf("BLE: Connected\n");
    g_instance->PushEvent({.conn = bt_conn_ref(conn), .type = Event::Type::kConnected});
}

void
BleServerZephyr::OnDisconnected(bt_conn* conn, uint8_t reason)
{
    printf("BLE: Disconnected: 0x%02x\n", reason);
    g_instance->PushEvent({.conn = conn, .type = Event::Type::kDisconnected});
}

void
BleServerZephyr::OnRecycled()
{
    g_instance->PushEvent({.type = Event::Type::kRecycled});
}

void
BleServerZephyr::OnCccChanged(const bt_gatt_attr*, uint16_t value)
{
    printf("BLE: Notifications %s\n", (value & BT_GATT_CCC_NOTIFY) ? "enabled" : "disabled");
    g_instance->PushEvent({.type = Event::Type::kSubscriptionChanged});
}

ssize_t
BleServerZephyr::OnWrite(bt_conn* conn,
                         const bt_gatt_attr* attr,
                         const void* buf,
                         uint16_t len,
                         uint16_t offset,
                         uint8_t flags)
{
    if (offset != 0)
    {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }

    const auto data = static_cast<const uint8_t*>(buf);
    g_instance->PushEvent({
        .data = std::vector<uint8_t>(data, data + len),
        .characteristic = static_cast<const Characteristic*>(attr->user_data),
        .type = Event::Type::kData,
    });

    return len;
}

void
BleServerZephyr::PushEvent(Event event)
{
    {
        std::scoped_lock lock(m_event_mutex);
        m_events.push_back(std::move(event));
    }

    m_notifier->Notify();
}

void
BleServerZephyr::RegisterService()
{
    // The service declaration, then the declaration and value of each characteristic, and the
    // CCC descriptor for notify characteristics
    m_attributes.reserve(1 + m_characteristics.size() * 3);
    m_attributes.push_back(MakeAttribute(&kPrimaryServiceUuid.uuid,
                                         BT_GATT_PERM_READ,
                                         bt_gatt_attr_read_service,
                                         nullptr,
                                         &m_service_uuid.uuid));

    // Pointers into m_attributes are taken after it's complete
    std::vector<size_t> value_indices;
    for (auto& characteristic : m_characteristics)
    {
        characteristic.declaration.uuid = &characteristic.uuid.uuid;
        m_attributes.push_back(MakeAttribute(&kCharacteristicUuid.uuid,
                                             BT_GATT_PERM_READ,
                                             bt_gatt_attr_read_chrc,
                                             nullptr,
                                             &characteristic.declaration));

        value_indices.push_back(m_attributes.size());
        if (characteristic.notify)
        {
            m_attributes.push_back(MakeAttribute(
                &characteristic.uuid.uuid, BT_GATT_PERM_NONE, nullptr, nullptr, &characteristic));
            m_attributes.push_back(MakeAttribute(&kCccUuid.uuid,
                                                 BT_GATT_PERM_READ | BT_GATT_PERM_WRITE,
                                                 bt_gatt_attr_read_ccc,
                                                 bt_gatt_attr_write_ccc,
                                                 &characteristic.ccc));
        }
        else
        {
            m_attributes.push_back(MakeAttribute(
                &characteristic.uuid.uuid, BT_GATT_PERM_WRITE, nullptr, OnWrite, &characteristic));
        }
    }

    for (size_t i = 0; i < m_characteristics.size(); i++)
    {
        m_characteristics[i].value_attribute = &m_attributes[value_indices[i]];
    }

    m_service.attrs = m_attributes.data();
    m_service.attr_count = m_attributes.size();
    if (auto err = bt_gatt_service_register(&m_service); err != 0)
    {
        printf("BLE: Service registration failed: %d\n", err);
    }
}

bool
BleServerZephyr::StartAdvertising(bool fast)
{
    static constexpr uint8_t kFlags = BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR;

    const auto name_length =
        std::min(static_cast<uint32_t>(m_device_name.size()), kMaxAdvertisedNameLength);
    const bt_data advertising[] = {
        {BT_DATA_FLAGS, sizeof(kFlags), &kFlags},
        {static_cast<uint8_t>(name_length == m_device_name.size() ? BT_DATA_NAME_COMPLETE
                                                                  : BT_DATA_NAME_SHORTENED),
         static_cast<uint8_t>(name_length),
         reinterpret_cast<const uint8_t*>(m_device_name.data())},
    };
    // Both don't fit in the advertising data, and Gadgetbridge identifies devices by name
    const bt_data scan_response[] = {
        {BT_DATA_UUID128_ALL, sizeof(m_service_uuid.val), m_service_uuid.val},
    };

    bt_le_adv_param parameters {};
    parameters.id = BT_ID_DEFAULT;
    parameters.options = BT_LE_ADV_OPT_CONN;
    const auto interval_ms = fast ? kFastAdvertisingIntervalMs : kSlowAdvertisingIntervalMs;
    parameters.interval_min = BT_GAP_MS_TO_ADV_INTERVAL(interval_ms);
    parameters.interval_max = BT_GAP_MS_TO_ADV_INTERVAL(interval_ms);

    if (auto err = bt_le_adv_start(&parameters,
                                   advertising,
                                   std::size(advertising),
                                   scan_response,
                                   std::size(scan_response));
        err != 0)
    {
        printf("BLE: Advertising failed: %d\n", err);
        return false;
    }

    m_advertising = true;
    if (fast)
    {
        m_fast_advertising_start = os::GetTimeStamp();
    }
    printf("BLE: Advertising as '%s', every %d ms\n", m_device_name.c_str(), interval_ms);

    return true;
}

void
BleServerZephyr::StopAdvertising()
{
    // Also a retry of the slow advertising
    m_fast_advertising_start = std::nullopt;
    if (!m_advertising)
    {
        return;
    }

    if (auto err = bt_le_adv_stop(); err != 0)
    {
        printf("BLE: Stopping the advertising failed: %d\n", err);
    }
    m_advertising = false;
}
