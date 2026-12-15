#pragma once

#include <atomic>
#include <cstdint>

/**
 * Temporary: BLE connection statistics for debugging, counted by the BLE server port (e.g.,
 * ble_server_zephyr) and read by anyone. Zero where nothing counts them.
 */
namespace ble_link_counters
{

inline std::atomic<uint32_t> connects {0};
/// Disconnects where the link was lost, e.g., supervision timeout (0x08)
inline std::atomic<uint32_t> lost {0};
/// Disconnects by the peer, e.g., remote user terminated (0x13)
inline std::atomic<uint32_t> dropped {0};
/// Other disconnects, e.g., by this side (0x16, also when entering night mode)
inline std::atomic<uint32_t> other {0};
/// The HCI reason of the last other disconnect
inline std::atomic<uint8_t> last_other_reason {0};

} // namespace ble_link_counters
