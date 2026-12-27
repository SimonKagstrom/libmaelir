#pragma once

namespace os
{

/**
 * @brief Reset the device immediately, without stopping the threads
 *
 * Not [[noreturn]], since the host stub and the unit test mock return. Can be called from interrupt
 * context on Zephyr, but not on the ESP32.
 */
void ResetDevice();

} // namespace os
