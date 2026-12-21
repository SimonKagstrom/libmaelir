#pragma once

#include "../event_notifier.hh"
#include "../listener_cookie.hh"
#include "../time.hh"

#include <cstdint>
#include <optional>
#include <span>

namespace hal
{

/**
 * @brief A 3-axis accelerometer with a sample FIFO, and motion and face-up detection
 *
 * Asynchronous, and used from one thread: requests are carried out over the bus in the
 * background, and the attached notifier tells the thread when to call Process().
 */
class IAccelerometer
{
public:
    /// Acceleration in milli-g, in the sensor's frame
    struct Sample
    {
        int16_t x;
        int16_t y;
        int16_t z;
    };

    /// The sample rates, also used for the motion detection
    enum class Rate : uint8_t
    {
        k0_781Hz,
        k1_563Hz,
        k3_125Hz,
        k6_25Hz,
        k12_5Hz,
        k25Hz,
        k50Hz,
        k100Hz,
    };

    /// When the device counts as facing up, i.e., with the sensor's Z axis upwards
    struct FaceUp
    {
        /// How long it must face up before it's reported
        milliseconds duration;
        /// The highest acceleration in the XY plane, 1000 * sin(tilt from horizontal)
        uint16_t max_tilt_mg;
    };

    /// The outcome of Process()
    struct Events
    {
        /// Samples read from the FIFO, oldest first. Valid until the next Process()
        std::span<const Sample> samples;
        /// Motion was detected
        bool motion {false};
        /// The device was turned to face up. Not repeated while it stays that way
        bool turned_face_up {false};
        /// The device didn't respond, or isn't the expected one. Select a mode again to retry
        bool failed {false};
    };

    virtual ~IAccelerometer() = default;

    /**
     * @brief Attach the notifier of the thread which calls Process()
     *
     * @param notifier notified, possibly from an interrupt, when Process() has work to do
     *
     * @return the cookie, which detaches the notifier when destroyed
     */
    virtual ListenerCookie AttachNotifier(IEventNotifier& notifier) = 0;

    /*
     * The modes. Each is applied in the background, and replaces a mode not yet applied
     */

    /**
     * @brief Turn off (standby), the lowest power
     */
    void Off()
    {
        Configure({.mode = Mode::kOff});
    }

    /**
     * @brief Detect motion only, without samples
     *
     * @param rate how often to sample for the motion detection
     * @param threshold_mg the change in acceleration that counts as motion
     * @param duration how long the motion must last before it's reported
     */
    void WakeOnMotion(Rate rate, uint16_t threshold_mg, milliseconds duration)
    {
        Configure({.motion_duration = duration,
                   .motion_threshold_mg = threshold_mg,
                   .rate = rate,
                   .mode = Mode::kMotionDetection});
    }

    /**
     * @brief Collect samples into the FIFO, reported at the watermark
     *
     * Also reported earlier, if something else is detected.
     *
     * @param rate the sample rate
     * @param watermark the samples collected before they are reported. Limited by the FIFO size
     * @param face_up detect when the device is turned to face up, if set
     */
    void Stream(Rate rate, uint8_t watermark, std::optional<FaceUp> face_up = std::nullopt)
    {
        Configure(
            {.face_up = face_up, .rate = rate, .mode = Mode::kStreaming, .watermark = watermark});
    }

    /**
     * @brief Collect samples, as Stream(), and detect motion, as WakeOnMotion(), at the same rate
     *
     * @param rate the sample rate
     * @param watermark the samples collected before they are reported. Limited by the FIFO size
     * @param threshold_mg the change in acceleration that counts as motion
     * @param duration how long the motion must last before it's reported
     */
    void
    StreamWithMotion(Rate rate, uint8_t watermark, uint16_t threshold_mg, milliseconds duration)
    {
        Configure({.motion_duration = duration,
                   .motion_threshold_mg = threshold_mg,
                   .rate = rate,
                   .mode = Mode::kStreaming,
                   .watermark = watermark});
    }

    /**
     * @brief Read the FIFO without waiting for the watermark, e.g., when motion is detected
     *
     * The samples are returned by a later Process()
     */
    virtual void RequestSamples() = 0;

    /**
     * @brief Advance the background work. Call from the thread when notified
     *
     * @return what happened since the last call
     */
    virtual Events Process() = 0;

protected:
    enum class Mode : uint8_t
    {
        kOff,
        kMotionDetection,
        kStreaming,
    };

    struct Configuration
    {
        /// kStreaming only
        std::optional<FaceUp> face_up {std::nullopt};
        milliseconds motion_duration {0};
        /// 0 for no motion detection
        uint16_t motion_threshold_mg {0};
        Rate rate {Rate::k12_5Hz};
        Mode mode {Mode::kOff};
        /// kStreaming only
        uint8_t watermark {1};
    };

    /**
     * @brief Apply a mode in the background, replacing one not yet applied
     *
     * @param configuration the mode, from one of the public mode methods
     */
    virtual void Configure(const Configuration& configuration) = 0;
};

} // namespace hal
