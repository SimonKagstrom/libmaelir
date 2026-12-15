#pragma once

#include "hal/i_ble_server.hh"
#include "mutex.hh"

#include <string>
#include <vector>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>

/**
 * @brief A BLE peripheral with one GATT service, on the Zephyr Bluetooth host
 *
 * The service is registered at runtime (CONFIG_BT_GATT_DYNAMIC_DB), so all characteristics must
 * be added before Start(). The Zephyr callbacks run in the Bluetooth host threads, so they queue
 * events and notify, and the IBleServer callbacks are then called from PollEvents().
 *
 * Only one instance is supported, since the Zephyr connection callbacks have no context.
 */
class BleServerZephyr : public hal::IBleServer
{
public:
    /// @param device_name the advertised name, and the GAP device name
    explicit BleServerZephyr(std::string device_name);

    ListenerCookie AttachConnectionListener(std::function<void(bool connected)> cb) final;

    void SetServiceUuid128(hal::Uuid128Span service_uuid) final;

    void AddWriteGattCharacteristics(hal::Uuid128Span uuid,
                                     std::function<void(std::span<const uint8_t>)> data_cb) final;

    void AddNotifyGattCharacteristics(hal::Uuid128Span uuid) final;

    bool Notify(hal::Uuid128Span uuid, std::span<const uint8_t> data) final;

    void Start(IEventNotifier& notifier) final;
    void SetEnabled(bool enabled) final;
    std::optional<milliseconds> PollEvents() final;

private:
    struct Characteristic
    {
        // Only used for notify characteristics
        bt_gatt_ccc_managed_user_data ccc {};
        std::function<void(std::span<const uint8_t>)> on_write;
        bt_gatt_chrc declaration {};
        // Set in Start()
        const bt_gatt_attr* value_attribute {nullptr};
        // 1-byte aligned
        bt_uuid_128 uuid {};
        bool notify {false};
    };

    struct Event
    {
        enum class Type : uint8_t
        {
            kConnected,
            kDisconnected,
            kRecycled,
            kSubscriptionChanged,
            kData,
        };

        std::vector<uint8_t> data;
        // Referenced, for kConnected. Only compared for kDisconnected
        bt_conn* conn {nullptr};
        const Characteristic* characteristic {nullptr};
        Type type;
    };

    // In the Bluetooth host context
    static void OnConnected(bt_conn* conn, uint8_t err);
    static void OnDisconnected(bt_conn* conn, uint8_t reason);
    static void OnRecycled();
    static void OnCccChanged(const bt_gatt_attr* attr, uint16_t value);
    static ssize_t OnWrite(bt_conn* conn,
                           const bt_gatt_attr* attr,
                           const void* buf,
                           uint16_t len,
                           uint16_t offset,
                           uint8_t flags);
    void PushEvent(Event event);

    void RegisterService();
    /**
     * @brief Advertise, fast for a while (see SlowDownAdvertising()) or slowly
     *
     * @return true if advertising. Fails, e.g., if the last connection isn't recycled yet
     */
    bool StartAdvertising(bool fast = true);
    void StopAdvertising();
    /**
     * @brief Switch to the slow advertising once the fast has gone on long enough
     *
     * @return when to call this again, or nullopt if not advertising fast
     */
    std::optional<milliseconds> SlowDownAdvertising();

    // Notifications fail until the peer has subscribed, so connected is reported first then
    bool IsSubscribed() const;
    void ReportConnection(bool connected);

    const std::string m_device_name;

    bt_uuid_128 m_service_uuid {};
    // Not resized after Start(), since the attributes point into it
    std::vector<Characteristic> m_characteristics;
    std::vector<bt_gatt_attr> m_attributes;
    bt_gatt_service m_service {};
    bt_conn_cb m_connection_callbacks {};

    // Only used from the BLE handler thread
    bt_conn* m_conn {nullptr};
    bool m_connection_reported {false};
    bool m_started {false};
    bool m_enabled {true};
    bool m_advertising {false};
    // When the fast advertising started, or nullopt if not advertising fast
    std::optional<milliseconds> m_fast_advertising_start;

    // Set before the Bluetooth host is enabled
    IEventNotifier* m_notifier {nullptr};
    os::mutex m_event_mutex;
    std::vector<Event> m_events;

    std::function<void(bool connected)> m_on_connection_changed {[](bool) { /* NOP */ }};
};
