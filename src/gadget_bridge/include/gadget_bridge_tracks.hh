#pragma once

#include "filesystem.hh"
#include "gadget_bridge_sender.hh"
#include "json_object.hh"
#include "timer_manager.hh"
#include "track_file.hh"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * @brief Sends recorded tracks to the phone, when the user asks for it in Gadgetbridge
 *
 * Gadgetbridge asks for a list of the tracks after the last one it has, and then for one at a time.
 * They are converted to CSV, and sent a few points at a time.
 *
 * The ids of the tracks are the filenames without the extension. Gadgetbridge expects a date and a
 * letter, e.g., 20261226a, and that later tracks have greater ids.
 */
class GadgetBridgeTracks
{
public:
    /// Where the track files (see track_file.hh) are. Subdirectories are ignored
    struct Storage
    {
        const Filesystem& filesystem;
        std::string_view directory;
        /// Including the dot, e.g., .trk
        std::string_view extension;
    };

    /// About 450 bytes
    static constexpr auto kPointsPerMessage = 10;
    /// The BLE server also limits the rate, but not in the simulator. This is about half a minute
    /// for an hour of recording. Gadgetbridge gives up after 5 seconds without a message
    static constexpr milliseconds kMessageInterval = 100ms;

    /// @param storage the tracks, or nullopt if there are none, i.e., an empty list is sent
    GadgetBridgeTracks(os::TimerManager& timer_manager,
                       GadgetBridgeSender& sender,
                       std::optional<Storage> storage);

    /** Handle "listRecs", i.e., send the ids of the tracks after the last synced one */
    void HandleListRequest(const JsonObject& json);

    /** Handle "fetchRec", i.e., send a track, or stop sending */
    void HandleFetchRequest(const JsonObject& json);

    /** Stop sending. Gadgetbridge asks for the whole track again the next time */
    void OnDisconnected();

private:
    /**
     * The steps between the points, while the track has the total at each. They are counted several
     * seconds at a time, but Gadgetbridge calculates the stride from the steps and distance of each
     * point, so they are spread out over the following points.
     */
    class StepSpreader
    {
    public:
        /// The steps to send with the next point. All that's left with the last one
        uint32_t Take(uint32_t total, bool is_last);

    private:
        uint32_t m_total {0};
        uint32_t m_sent {0};
        // To spread the rest over
        uint32_t m_points_left {0};
    };

    /// The track being sent
    struct Transfer
    {
        std::string id;
        // Nothing if it can't be read
        std::optional<TrackFileReader> reader;
        // Read in advance, to know which one is the last
        std::optional<TrackPoint> next_point;
        StepSpreader steps;
        // Of the next message. Gadgetbridge aborts if one is missing
        uint32_t count;
        os::TimerHandle timer;
    };

    std::vector<std::string> ListAfter(std::string_view id) const;
    std::optional<TrackFileReader> OpenTrack(std::string_view id) const;

    // Send the next points, or the end. Returns false after the end
    bool SendNext();
    // The next lines, or empty if there are no more
    std::string ReadLines();

    os::TimerManager& m_timer_manager;
    GadgetBridgeSender& m_sender;
    const std::optional<Storage> m_storage;

    std::optional<Transfer> m_transfer;
};
