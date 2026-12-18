#include "gadget_bridge_calendar.hh"

#include "gadget_bridge_parse.hh"
#include "json_writer.hh"

#include <algorithm>
#include <array>
#include <ranges>
#include <utility>

using namespace gadget_bridge;

uint8_t
gadget_bridge::ArgbToCalendarColor(uint32_t argb)
{
    constexpr uint8_t kBlue = 0b001;

    // Red, green and blue, in the order of the 3-bit colour's bits
    const auto channels =
        std::array<uint32_t, 3> {(argb >> 16) & 0xff, (argb >> 8) & 0xff, argb & 0xff};
    const auto [low, high] = std::ranges::minmax(channels);
    if (low == high)
    {
        return kBlue;
    }

    // The strongest channel, plus the middle one if nearer the strongest than the weakest, i.e.,
    // the nearest hue. Never all or none of them
    uint8_t out = 0;
    for (auto i = 0uz; i < channels.size(); i++)
    {
        if (channels[i] * 2 > low + high)
        {
            out |= 0b100 >> i;
        }
    }

    return out;
}

uint32_t
GadgetBridgeCalendar::StoredEvent::Start(int16_t timezone_minutes) const
{
    if (!all_day)
    {
        return start;
    }

    return static_cast<uint32_t>(
        std::max<int64_t>(static_cast<int64_t>(start) - timezone_minutes * 60, 0));
}

uint64_t
GadgetBridgeCalendar::StoredEvent::End(int16_t timezone_minutes) const
{
    return static_cast<uint64_t>(Start(timezone_minutes)) + duration;
}

GadgetBridgeCalendar::GadgetBridgeCalendar(os::TimerManager& timer_manager,
                                           ApplicationState& state,
                                           GadgetBridgeSender& sender)
    : m_timer_manager(timer_manager)
    , m_state(state)
    , m_sender(sender)
{
}

void
GadgetBridgeCalendar::HandleEvent(const JsonObject& json)
{
    /*
     * Added or changed. The texts are cut by Gadgetbridge, and all-day events start at UTC
     * midnight and last whole days:
     *
     * {"t":"calendar","id":2741,"type":0,"timestamp":1765440000,"durationInSeconds":3600,
     *  "title":"Dentist","description":"...","location":"...","calName":"Personal",
     *  "color":-14069085,"allDay":false}
     */
    const auto id = json.Get<int64_t>("id");
    const auto start = json.Get<uint32_t>("timestamp");
    if (!id || !start)
    {
        return;
    }

    auto event = StoredEvent {
        .title = GetString(json, "title"),
        .id = *id,
        .start = *start,
        .duration = json.Get<uint32_t>("durationInSeconds").value_or(0),
        // A Java int
        .color = ArgbToCalendarColor(static_cast<uint32_t>(json.Get<int64_t>("color").value_or(0))),
        .all_day = json.Get<bool>("allDay").value_or(false),
    };

    const auto now = m_state.Get<AS::clock>();
    const auto timezone = m_state.Get<AS::timezone>();

    // A change replaces it
    m_events.erase(std::ranges::remove(m_events, event.id, &StoredEvent::id).begin(),
                   m_events.end());

    // Gadgetbridge only removes ended events at its next sync, so don't let them take a slot
    if (event.End(timezone) > now)
    {
        if (!m_events.full())
        {
            m_events.push_back(std::move(event));
        }
        else
        {
            // Keep the earliest ones, i.e., drop the one starting last (possibly this one)
            m_sync_needed = true;

            auto last = std::ranges::max_element(
                m_events, {}, [timezone](const auto& e) { return e.Start(timezone); });
            if (last->Start(timezone) > event.Start(timezone))
            {
                *last = std::move(event);
            }
        }
    }

    m_updated = std::max<uint32_t>(now, 1);
    Publish();
}

void
GadgetBridgeCalendar::HandleEventRemoval(const JsonObject& json)
{
    // Deleted, or outside the synced window: {"t":"calendar-","id":2741}, or several at once
    // as an array
    auto ids = json.GetArray<int64_t>("id");
    if (const auto id = json.Get<int64_t>("id"))
    {
        ids.push_back(*id);
    }
    if (ids.empty())
    {
        return;
    }

    // Unknown ones are ignored, e.g., those which have ended here
    m_events.erase(
        std::ranges::remove_if(
            m_events, [&ids](const auto& e) { return std::ranges::find(ids, e.id) != ids.end(); })
            .begin(),
        m_events.end());

    m_updated = std::max<uint32_t>(m_state.Get<AS::clock>(), 1);
    Publish();
}

void
GadgetBridgeCalendar::HandleSyncStart()
{
    SendIds();
}

void
GadgetBridgeCalendar::OnConnected()
{
    if (!m_sync_needed)
    {
        return;
    }

    m_sync_timer = m_timer_manager.StartTimer(kSyncDelay, [this]() {
        RequestSync();
        return std::nullopt;
    });
}

void
GadgetBridgeCalendar::OnTimezoneChanged()
{
    Publish();
}

void
GadgetBridgeCalendar::Publish()
{
    const auto now = m_state.Get<AS::clock>();
    const auto timezone = m_state.Get<AS::timezone>();

    m_events.erase(
        std::ranges::remove_if(m_events,
                               [now, timezone](const auto& e) { return e.End(timezone) <= now; })
            .begin(),
        m_events.end());

    // By start, and then id for a stable order
    etl::vector<const StoredEvent*, kStoredEvents> next;
    for (const auto& event : m_events)
    {
        next.push_back(&event);
    }
    std::ranges::sort(
        next, {}, [timezone](const auto* e) { return std::pair {e->Start(timezone), e->id}; });

    Calendar calendar {.events = {}, .updated = m_updated};
    calendar.events.reserve(std::min(next.size(), kPublishedEvents));
    for (const auto* event : next | std::views::take(kPublishedEvents))
    {
        calendar.events.push_back({
            .title = event->title,
            .start = event->Start(timezone),
            .duration = event->duration,
            .color = event->color,
        });
    }

    m_state.Set<AS::calendar>(std::move(calendar));

    // E.g., ended events made room for dropped ones
    RequestSync();

    // Again when the next one ends. Released from its own callback, which is allowed
    m_end_timer = nullptr;
    if (m_events.empty())
    {
        return;
    }

    // Before the clock is set, until it is. At most a day, since the timeout is 32-bit
    constexpr uint64_t kMaxDelay = 24 * 60 * 60;
    const auto next_end = std::ranges::min(
        m_events | std::views::transform([timezone](const auto& e) { return e.End(timezone); }));
    const auto delay = now == 0
                           ? milliseconds(1min)
                           : seconds(static_cast<uint32_t>(std::min(next_end - now, kMaxDelay))) +
                                 kEndMargin;

    m_end_timer = m_timer_manager.StartTimer(delay, [this]() {
        Publish();
        return std::nullopt;
    });
}

void
GadgetBridgeCalendar::RequestSync()
{
    // When full, the resent events would just be dropped again
    if (!m_sync_needed || m_events.full() || !m_state.Get<AS::bluetooth::connected>())
    {
        return;
    }

    SendIds();
}

void
GadgetBridgeCalendar::SendIds()
{
    m_sync_needed = false;
    m_sync_timer = nullptr;

    /*
     * Gadgetbridge then removes the ones it doesn't know with "calendar-", and sends the ones
     * it has but which aren't listed:
     *
     * {"t":"force_calendar_sync","ids":[2741,2742]}
     */
    etl::vector<int64_t, kStoredEvents> ids;
    for (const auto& event : m_events)
    {
        ids.push_back(event.id);
    }

    m_sender.Send(JsonWriter().Add("t", "force_calendar_sync").Add("ids", ids).ToString());
}
