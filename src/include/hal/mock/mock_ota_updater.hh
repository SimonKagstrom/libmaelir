#pragma once

#include "hal/i_ota_updater.hh"
#include "test.hh"

class MockOtaUpdater : public hal::IOtaUpdater
{
public:
    MAKE_CONST_MOCK0(ApplicationHasBeenUpdated, bool(), override);
    MAKE_MOCK0(MarkApplicationAsValid, void(), override);
    MAKE_MOCK0(GetInstructions, std::string(), override);
    MAKE_MOCK1(Update, void(std::function<void(uint8_t)>), override);
    MAKE_MOCK0(Stop, void(), override);
};
