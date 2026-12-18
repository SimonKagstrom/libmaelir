#pragma once

#include "application_state.hh"
#include "gadget_bridge_sender.hh"
#include "json_object.hh"
#include "timer_manager.hh"

#include <etl/vector.h>
#include <string>

namespace gadget_bridge
{

/**
 * The nearest of the six saturated 3-bit colours (as CalendarEvent::color) by hue, for a
 * calendar's ARGB colour. Greys, which have no hue, give blue.
 */
uint8_t ArgbToCalendarColor(uint32_t argb);

} // namespace gadget_bridge

/** Calendar events from the phone, published as the next ones to AS::calendar */
class GadgetBridgeCalendar
{
public:
    /// Calendar events kept, to publish as earlier ones end. Gadgetbridge sends 7 days ahead
    /// by default. The ones starting last are dropped when full
    static constexpr size_t kStoredEvents = 64;

    /// The next calendar events in AS::calendar
    static constexpr size_t kPublishedEvents = 16;

    /// After an event ends until it's removed. AS::clock is updated each minute, so this is
    /// to see it pass the end then
    static constexpr milliseconds kEndMargin = 5s;

    /// After connecting until the calendar sync request. Gadgetbridge only resends the events
    /// once the device is initialized, so a request sent directly would be lost
    static constexpr milliseconds kSyncDelay = 10s;

    GadgetBridgeCalendar(os::TimerManager& timer_manager,
                         ApplicationState& state,
                         GadgetBridgeSender& sender);

    /** Handle "calendar", i.e., an added or changed event */
    void HandleEvent(const JsonObject& json);

    /** Handle "calendar-", i.e., removed events */
    void HandleEventRemoval(const JsonObject& json);

    /** Handle "force_calendar_sync_start", sent by Gadgetbridge when the time is set */
    void HandleSyncStart();

    /** The phone has connected: request missing events, after a delay */
    void OnConnected();

    /** All-day events start at local midnight, so republish */
    void OnTimezoneChanged();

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

    // Drop the ended events, set AS::calendar to the next ones, and restart the timer for the
    // next end
    void Publish();
    // Ask Gadgetbridge to send the missing events, if needed, connected and there's room
    void RequestSync();
    // Send the stored ids, so that Gadgetbridge removes the unknown ones and sends the missing
    void SendIds();

    os::TimerManager& m_timer_manager;
    ApplicationState& m_state;
    GadgetBridgeSender& m_sender;

    // In arrival order
    etl::vector<StoredEvent, kStoredEvents> m_events;
    // The clock when an event was last received, but at least 1 (also before the clock is set)
    uint32_t m_updated {0};
    // Gadgetbridge only sends the events it thinks are missing here, so this is set on boot
    // (with nothing stored) and when an event is dropped
    bool m_sync_needed {true};

    os::TimerHandle m_end_timer;
    os::TimerHandle m_sync_timer;
};
