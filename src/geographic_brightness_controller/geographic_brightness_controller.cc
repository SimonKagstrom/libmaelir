#include "geographic_brightness_controller.hh"

#include "sun_elevation.hh"

namespace
{

// How far ahead to look to see if the sun is rising or setting
constexpr auto kSunDirectionSeconds = 5 * 60;

BrightnessLevel
LevelFromElevation(float sun_elevation)
{
    if (sun_elevation < -6)
    {
        // Darker than civil twilight
        return BrightnessLevel::kNight;
    }
    if (sun_elevation < 0)
    {
        return BrightnessLevel::kDusk;
    }
    if (sun_elevation < 10)
    {
        return BrightnessLevel::kLowSun;
    }

    return BrightnessLevel::kDay;
}

} // namespace

BrightnessLevel
AutoBrightnessLevel(float sun_elevation, bool sun_rising, std::optional<BrightnessLevel> current)
{
    const auto target = LevelFromElevation(sun_elevation);

    if (!current)
    {
        return target;
    }

    return sun_rising ? std::max(*current, target) : std::min(*current, target);
}


GeographicBrightnessController::GeographicBrightnessController(hal::IDisplayBrightness& display,
                                                               ApplicationState& state,
                                                               const Levels& levels,
                                                               const GpsPosition& fallback_position)
    : m_display(display)
    , m_state(state)
    , m_levels(levels)
    , m_state_listener(
          m_state.AttachListener<AS::gps::status, AS::configuration::brightness_mode>(*this))
    , m_position(fallback_position)
{
}

std::optional<milliseconds>
GeographicBrightnessController::OnActivation()
{
    if (m_state.Get<AS::gps::status>() == GpsStatus::kPositionValid)
    {
        // Kept also when the fix is lost
        m_position = m_state.Get<AS::gps::position>()->position;
    }

    const auto mode = m_state.Get<AS::configuration::brightness_mode>();
    if (mode != BrightnessMode::kAuto)
    {
        // Start over when auto is selected again
        m_auto_level = std::nullopt;
        m_clock_listener.Reset();
    }
    else if (!m_clock_listener)
    {
        m_clock_listener = m_state.AttachListener<AS::clock>(*this);
    }

    uint8_t percent = m_levels.day;
    switch (mode)
    {
    case BrightnessMode::kLow:
        percent = m_levels.dusk;
        break;
    case BrightnessMode::kMedium:
        percent = m_levels.low_sun;
        break;
    case BrightnessMode::kMax:
    case BrightnessMode::kValueCount:
        break;
    case BrightnessMode::kAuto:
        percent = AutoBrightness();
        break;
    }

    m_display.SetBrightness(percent);

    return std::nullopt;
}

uint8_t
GeographicBrightnessController::AutoBrightness()
{
    const auto utc = m_state.Get<AS::clock>();
    if (utc == 0)
    {
        // The time is not yet known
        return m_levels.day;
    }

    const auto elevation = SunElevation(utc, m_position);
    const auto sun_rising = SunElevation(utc + kSunDirectionSeconds, m_position) > elevation;

    m_auto_level = AutoBrightnessLevel(elevation, sun_rising, m_auto_level);

    return LevelPercent(*m_auto_level);
}

uint8_t
GeographicBrightnessController::LevelPercent(BrightnessLevel level) const
{
    switch (level)
    {
    case BrightnessLevel::kNight:
        return m_levels.night;
    case BrightnessLevel::kDusk:
        return m_levels.dusk;
    case BrightnessLevel::kLowSun:
        return m_levels.low_sun;
    case BrightnessLevel::kDay:
        break;
    }

    return m_levels.day;
}
