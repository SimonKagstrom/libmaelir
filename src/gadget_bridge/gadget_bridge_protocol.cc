#include "gadget_bridge_protocol.hh"

#include "gadget_bridge_parse.hh"

#include <cstdio>

using namespace gadget_bridge;

GadgetBridgeProtocol::GadgetBridgeProtocol(os::TimerManager& timer_manager,
                                           ApplicationState& state,
                                           PostOffice<MSG::AllMessages>& post_office,
                                           IEventNotifier& notifier,
                                           std::optional<GadgetBridgeTracks::Storage> track_storage)
    : m_post_office(post_office)
    , m_state_listener(state.AttachListener<AS::battery::charging,
                                            AS::battery::soc,
                                            AS::bluetooth::connected,
                                            AS::timezone>(notifier))
    , m_state_cache(state)
    , m_calendar(timer_manager, state, m_sender)
    , m_calls(timer_manager, state, post_office, m_sender)
    , m_device(state, post_office, m_sender)
    , m_navigation(timer_manager, state)
    , m_notifications(post_office, m_sender)
    , m_tracks(timer_manager, m_sender, track_storage)
    , m_weather(state, m_sender)
{
    m_mailbox = m_post_office.Subscribe<MSG::answer_call,
                                        MSG::decline_call,
                                        MSG::hangup_call,
                                        MSG::user_dismissed_message,
                                        MSG::send_steps,
                                        MSG::find_phone>(notifier);
}

void
GadgetBridgeProtocol::SetSender(std::function<void(std::string_view)> sender)
{
    m_sender.SetSender(std::move(sender));
}

void
GadgetBridgeProtocol::Poll()
{
    // On changes, and on connect since the phone doesn't remember it
    auto& co = m_state_cache.Pull();
    auto just_connected = false;
    auto battery_changed = false;

    co.OnNewValue<AS::bluetooth::connected>([this, &just_connected](auto connected) {
        if (connected)
        {
            just_connected = true;
        }
        else
        {
            m_navigation.OnDisconnected();
            m_tracks.OnDisconnected();
        }
    });
    co.OnNewValue<AS::timezone>([this](auto) { m_calendar.OnTimezoneChanged(); });

    // The status is the battery, so only with one
    if constexpr (kHasBattery)
    {
        const auto on_battery = [&battery_changed](auto) { battery_changed = true; };
        co.OnNewValue<AS::battery::soc>(on_battery).OnNewValue<AS::battery::charging>(on_battery);

        // Once, also when several of them changed in the same pull
        if ((just_connected || battery_changed) && co.Get<AS::bluetooth::connected>())
        {
            m_device.SendStatus(co.Get<AS::battery::soc>(), co.Get<AS::battery::charging>());
        }
    }
    if (just_connected)
    {
        m_weather.Request();
        m_calendar.OnConnected();
        m_device.OnConnected();
    }

    m_mailbox->Collect()
        .On<MSG::answer_call>([this]() { m_calls.Answer(); })
        .On<MSG::decline_call>([this]() { m_calls.Decline(); })
        .On<MSG::hangup_call>([this]() { m_calls.Hangup(); })
        .On<MSG::user_dismissed_message>([this](const MSG::user_dismissed_message& msg) {
            m_notifications.OnUserDismissed(msg.id);
        })
        .On<MSG::send_steps>([this](const MSG::send_steps& msg) { m_device.AddSteps(msg); })
        .On<MSG::find_phone>([this]() { m_device.FindPhone(); });
}

void
GadgetBridgeProtocol::PushLine(std::string_view line)
{
    if (auto time = ParseSetTime(line))
    {
        printf("GB: time %u, timezone %d minutes\n",
               static_cast<unsigned>(time->utc),
               time->timezone_minutes.value_or(0));
        m_post_office.Send<MSG::network_time>(*time);
        return;
    }

    // The raw line, since printing the parsed JSON would need another copy of it
    printf("GB: %.*s\n", static_cast<int>(line.size()), line.data());

    auto json = ParseLine(line);
    if (!json)
    {
        printf("GB: ignoring the line\n");
        return;
    }

    const auto type = GetString(*json, "t");
    if (type == "nav")
    {
        m_navigation.Handle(*json);
    }
    else if (type == "call")
    {
        m_calls.Handle(*json);
    }
    else if (type == "notify")
    {
        m_notifications.Handle(*json);
    }
    else if (type == "notify-")
    {
        m_notifications.HandleRemoval(*json);
    }
    else if (type == "weather")
    {
        m_weather.Handle(*json);
    }
    else if (type == "calendar")
    {
        m_calendar.HandleEvent(*json);
    }
    else if (type == "calendar-")
    {
        m_calendar.HandleEventRemoval(*json);
    }
    else if (type == "force_calendar_sync_start")
    {
        m_calendar.HandleSyncStart();
    }
    else if (type == "is_gps_active")
    {
        m_device.HandleGpsActiveRequest();
    }
    else if (type == "find")
    {
        m_device.HandleFind(*json);
    }
    else if (type == "listRecs")
    {
        m_tracks.HandleListRequest(*json);
    }
    else if (type == "fetchRec")
    {
        m_tracks.HandleFetchRequest(*json);
    }
}
