// Messages used by OtaUpdater, which applications using it include in their AllMessages
#pragma once

#include <tuple>

namespace MSG
{

// The running application works, so a new one is kept instead of being rolled back. Sent by the
// application, which decides when, e.g., after a while. Ignored if it's not newly updated
struct application_is_valid
{
};

using OtaMessages = std::tuple<application_is_valid>;

} // namespace MSG
