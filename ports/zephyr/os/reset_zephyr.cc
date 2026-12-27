#include "reset_device.hh"

#include <zephyr/sys/reboot.h>

void
os::ResetDevice()
{
    sys_reboot(SYS_REBOOT_COLD);
}
