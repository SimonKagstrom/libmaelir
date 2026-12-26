#include "gadget_bridge_tracks.hh"

#include "gadget_bridge_parse.hh"
#include "json_writer.hh"

#include <fmt/format.h>
#include <iterator>

using namespace gadget_bridge;

namespace
{

// The names are the ones Gadgetbridge looks for. Each line must have all fields, but they can be
// blank
constexpr auto kHeader = std::string_view("Time,Latitude,Longitude,Altitude,Heartrate\n");

// E.g., 1798279200,-59.329300,-118.068600,1025.5,150
constexpr auto kMaxLineSize = 56uz;

void
AppendLine(std::string& out, const TrackPoint& point)
{
    auto it = std::back_inserter(out);

    fmt::format_to(
        it, "{},{:.6f},{:.6f},", point.utc, point.position.latitude, point.position.longitude);
    if (point.altitude)
    {
        fmt::format_to(it, "{:.1f}", *point.altitude);
    }
    out += ',';
    if (point.heart_rate)
    {
        fmt::format_to(it, "{}", *point.heart_rate);
    }
    out += '\n';
}

} // namespace

GadgetBridgeTracks::GadgetBridgeTracks(os::TimerManager& timer_manager,
                                       GadgetBridgeSender& sender,
                                       std::optional<Storage> storage)
    : m_timer_manager(timer_manager)
    , m_sender(sender)
    , m_storage(storage)
{
}

void
GadgetBridgeTracks::HandleListRequest(const JsonObject& json)
{
    /*
     * {"t":"listRecs","id":"20261224a"}, with the last synced one, which is answered with
     *
     * {"t":"actTrksList","list":["20261225a","20261226a"]}
     */
    m_sender.Send(JsonWriter()
                      .Add("t", "actTrksList")
                      .Add("list", ListAfter(GetString(json, "id")))
                      .ToString());
}

void
GadgetBridgeTracks::HandleFetchRequest(const JsonObject& json)
{
    /*
     * {"t":"fetchRec","id":"20261225a","last":"false"}, which is answered with
     *
     * {"t":"actTrk","log":"20261225a","cnt":0,"lines":"erase"}
     * {"t":"actTrk","log":"20261225a","cnt":1,"lines":"Time,Latitude,[...]\n1798279200,[...]\n"}
     * ...
     * {"t":"actTrk","log":"20261225a","cnt":7}
     *
     * The first clears what's left from an interrupted transfer, and the last one is the end.
     */
    m_transfer = std::nullopt;

    const auto id = GetString(json, "id");
    if (id.empty() || id == "stop")
    {
        return;
    }

    // Also if it can't be read. It's then empty in Gadgetbridge, which continues with the next.
    // Without an answer, it would never get past this one
    m_transfer = Transfer {.id = id, .reader = OpenTrack(id), .count = 0, .timer = nullptr};

    m_sender.Send(JsonWriter()
                      .Add("t", "actTrk")
                      .Add("log", id)
                      .Add("cnt", m_transfer->count++)
                      .Add("lines", "erase")
                      .ToString());

    m_transfer->timer =
        m_timer_manager.StartTimer(kMessageInterval, [this]() -> std::optional<milliseconds> {
            if (SendNext())
            {
                return kMessageInterval;
            }

            m_transfer = std::nullopt;
            return std::nullopt;
        });
}

void
GadgetBridgeTracks::OnDisconnected()
{
    m_transfer = std::nullopt;
}

std::vector<std::string>
GadgetBridgeTracks::ListAfter(std::string_view id) const
{
    std::vector<std::string> out;
    if (!m_storage)
    {
        return out;
    }

    for (auto& entry : m_storage->filesystem.ListDirectory(m_storage->directory))
    {
        if (entry.is_directory || !entry.name.ends_with(m_storage->extension))
        {
            continue;
        }

        entry.name.resize(entry.name.size() - m_storage->extension.size());
        if (entry.name > id)
        {
            out.push_back(std::move(entry.name));
        }
    }

    return out;
}

std::optional<TrackFileReader>
GadgetBridgeTracks::OpenTrack(std::string_view id) const
{
    if (!m_storage)
    {
        return std::nullopt;
    }

    return TrackFileReader::Open(
        m_storage->filesystem,
        fmt::format("{}/{}{}", m_storage->directory, id, m_storage->extension));
}

bool
GadgetBridgeTracks::SendNext()
{
    const auto lines = ReadLines();

    auto message = JsonWriter();
    message.Add("t", "actTrk").Add("log", m_transfer->id).Add("cnt", m_transfer->count++);
    if (!lines.empty())
    {
        message.Add("lines", lines);
    }
    m_sender.Send(message.ToString());

    return !lines.empty();
}

std::string
GadgetBridgeTracks::ReadLines()
{
    std::string out;
    out.reserve(kHeader.size() + kPointsPerMessage * kMaxLineSize);

    // The first one after the erase
    if (m_transfer->count == 1)
    {
        out += kHeader;
    }

    for (auto i = 0; i < kPointsPerMessage && m_transfer->reader; i++)
    {
        if (const auto point = m_transfer->reader->ReadNext())
        {
            AppendLine(out, *point);
        }
        else
        {
            m_transfer->reader = std::nullopt;
        }
    }

    return out;
}
