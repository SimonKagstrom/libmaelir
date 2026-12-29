#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace hal
{

class IOtaUpdater
{
public:
    virtual ~IOtaUpdater() = default;

    /// Return if the current application is newly updated, and not yet marked as valid
    virtual bool ApplicationHasBeenUpdated() const = 0;

    /// Mark the currently running application as valid (disable rollback)
    virtual void MarkApplicationAsValid() = 0;

    /// Return what the user should do to update, to show on the display. Can change, e.g., when the
    /// Wifi is connected
    virtual std::string GetInstructions() = 0;

    /**
     * @brief Accept an update. This might be a blocking call
     *
     * @param progress called with the progress in percent, possibly from another thread
     */
    virtual void Update(std::function<void(uint8_t)> progress) = 0;

    /// Stop accepting an update, after which Update() can be called again
    virtual void Stop() = 0;
};

} // namespace hal
