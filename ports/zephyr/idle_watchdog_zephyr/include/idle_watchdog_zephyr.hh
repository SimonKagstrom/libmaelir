#pragma once

/**
 * @brief Pet the watchdog from the idle thread, from now on
 *
 * For a watchdog started by the bootloader, with its first channel. Each time the CPU goes to
 * sleep it's petted, so this adds no wakeups. The timeout must be longer than the longest sleep,
 * which is 256 s with Zephyr's nRF RTC timer.
 *
 * Catches a halted CPU and threads which never sleep, but not deadlocks, since the idle thread
 * still runs then. Harmless if the watchdog isn't running.
 */
void StartIdleWatchdogPetting();
