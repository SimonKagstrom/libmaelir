#pragma once

#include "application_state.hh"
#include "json_object.hh"
#include "messages.hh"
#include "post_office.hh"
#include "timer_manager.hh"

#include <etl/vector.h>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

class GadgetBridgeProtocol
{
public:
    /// A call is ended after this, in case the end is lost (e.g., seen in a car)
    static constexpr milliseconds kCallTimeout = 10min;

    /// Calendar events kept, to publish as earlier ones end. Gadgetbridge sends 7 days ahead
    /// by default. The ones starting last are dropped when full
    static constexpr size_t kStoredCalendarEvents = 64;

    /// The next calendar events in AS::calendar
    static constexpr size_t kPublishedCalendarEvents = 16;

    /// After an event ends until it's removed. AS::clock is updated each minute, so this is
    /// to see it pass the end then
    static constexpr milliseconds kCalendarEndMargin = 5s;

    /// After connecting until the calendar sync request. Gadgetbridge only resends the events
    /// once the device is initialized, so a request sent directly would be lost
    static constexpr milliseconds kCalendarSyncDelay = 10s;

    GadgetBridgeProtocol(os::TimerManager& timer_manager,
                         ApplicationState& state,
                         PostOffice<MSG::AllMessages>& post_office,
                         IEventNotifier& notifier);

    // Handle a complete line (without the newline) from Gadgetbridge
    void PushLine(std::string_view line);

    // Set how to send data back to Gadgetbridge
    void SetSender(std::function<void(std::string_view)> sender);

    void Poll();

    // Parse a GB({...}) line, or nullopt if it's not a (valid) GB message
    static std::optional<JsonObject> ParseLine(std::string_view line);

    // Parse the time line Gadgetbridge sends on connect, e.g.,
    // "\x10setTime(1729771234);E.setTimeZone(2.0);...", or nullopt if it's not one
    static std::optional<MSG::network_time> ParseSetTime(std::string_view line);

    // Convert a Gadgetbridge distance ("300 m", "1.4 km", "0.2 mi", "500 ft") to meters,
    // or 0 if it can't be parsed
    static uint32_t DistanceToMeters(std::string_view distance);

    // Round to 5 m (below 100 m) or 10 m, to avoid a flickering display. Non-zero distances
    // stay non-zero, since 0 means no navigation
    static uint32_t RoundDistance(uint32_t meters);

    /** Simplify an OpenWeatherMap condition code, as in version 1 weather */
    static WeatherCondition OwmCodeToCondition(uint32_t code);

    /** Simplify a Gadgetbridge condition code (OpenWeatherMap code index), as in version 2 */
    static WeatherCondition GadgetbridgeCodeToCondition(uint8_t code);

    /**
     * Decode the base64 binary data ("d") of version 2 weather, or nullopt if broken.
     *
     * Sets the measurements, but not e.g., the location, valid or updated. Forecasts after
     * them are ignored.
     */
    static std::optional<Weather> DecodeWeatherV2(std::string_view data);

    /**
     * The nearest of the six saturated 3-bit colours (as CalendarEvent::color) by hue, for a
     * calendar's ARGB colour. Greys, which have no hue, give blue.
     */
    static uint8_t ArgbToCalendarColor(uint32_t argb);

private:
    /// A calendar event as Gadgetbridge sends it
    struct StoredEvent
    {
        std::string title;
        int64_t id;        ///< A Java long, sent back as is
        uint32_t start;    ///< Seconds since the epoch. UTC midnight for all-day events
        uint32_t duration; ///< Seconds
        uint8_t color;     ///< As CalendarEvent::color
        bool all_day;

        /// The start, with all-day events moved to local midnight
        uint32_t Start(int16_t timezone_minutes) const;

        /// The end (as Start()), 64-bit since the duration is from the phone
        uint64_t End(int16_t timezone_minutes) const;
    };

    void HandleNavigationEvent(const JsonObject& json);
    void HandleCallEvent(const JsonObject& json);
    void HandleNotification(const JsonObject& json);
    void HandleNotificationRemoval(const JsonObject& json);
    void HandleWeather(const JsonObject& json);
    void HandleCalendarEvent(const JsonObject& json);
    void HandleCalendarEventRemoval(const JsonObject& json);
    // Drop the ended events, set AS::calendar to the next ones, and restart the timer for the
    // next end
    void PublishCalendar();
    // Ask Gadgetbridge to send the missing events, if needed, connected and there's room
    void RequestCalendarSync();
    // Send the stored ids, so that Gadgetbridge removes the unknown ones and sends the missing
    void SendCalendarIds();
    void RequestWeather();
    void SendStatus(uint8_t soc, bool charging);
    void SendCallControl(std::string_view command);
    // Set AS::call_ongoing, and (re)start the timeout
    void CallStarted();
    void CallEnded();
    // Send the steps not yet sent, if connected
    void SendUnsentSteps();
    void Send(std::string json);

    std::function<void(std::string_view)> m_sender {[](auto) {}};

    os::TimerManager& m_timer_manager;
    ApplicationState& m_state;
    PostOffice<MSG::AllMessages>& m_post_office;

    ListenerCookie m_state_listener;
    ApplicationState::PartialReadOnlyCache<AS::battery::soc,
                                           AS::battery::charging,
                                           AS::bluetooth::connected,
                                           AS::timezone>
        m_state_cache;

    std::unique_ptr<Mailbox<MSG::AllMessages>> m_mailbox;

    // In arrival order
    etl::vector<StoredEvent, kStoredCalendarEvents> m_calendar;
    // The clock when an event was last received, but at least 1 (also before the clock is set)
    uint32_t m_calendar_updated {0};
    // From MSG::send_steps, not yet sent, e.g., while disconnected
    uint32_t m_unsent_steps {0};
    // Gadgetbridge only sends the events it thinks are missing here, so this is set on boot
    // (with nothing stored) and when an event is dropped
    bool m_calendar_sync_needed {true};

    os::TimerHandle m_navigation_active_timer;
    os::TimerHandle m_call_timeout;
    os::TimerHandle m_calendar_timer;
    os::TimerHandle m_calendar_sync_timer;
};
