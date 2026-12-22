#pragma once

#include "i_hourly_histogram.hh"

namespace hal
{

/**
 * @brief The CPU wakeups per local hour, a debug feature for the power use
 *
 * Defined by the port library, e.g., wakeup_histogram_zephyr, which must be linked if this is
 * used. The port adds to it, so Add() should not be called.
 */
IHourlyHistogram& WakeupHistogram();

} // namespace hal
