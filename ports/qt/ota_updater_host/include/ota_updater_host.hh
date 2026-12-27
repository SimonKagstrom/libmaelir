#pragma once

#include "hal/i_ota_updater.hh"

class OtaUpdaterHost : public hal::IOtaUpdater
{
public:
    OtaUpdaterHost(bool updated);

private:
    void Update(std::function<void(uint8_t)> progress) final;

    void Stop() final;

    bool ApplicationHasBeenUpdated() const final;

    void MarkApplicationAsValid() final;

    std::string GetInstructions() final;

    const bool m_updated;
};
