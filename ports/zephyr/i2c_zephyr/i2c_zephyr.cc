#include "i2c_zephyr.hh"

#include "mutex.hh"

#include <algorithm>
#include <mutex>

// Write, read and completion callback for each transfer. Shared by all instances
RTIO_DEFINE(i2c_zephyr_rtio, I2cZephyrBase::kMaxTransfers * 3, 1);

namespace
{

// rtio_submit() takes everything acquired, also by other threads, so acquire/submit is serialized
os::mutex g_submit_mutex;

} // namespace

I2cZephyrBase::I2cZephyrBase(const device* bus,
                             std::span<uint8_t> write_buffer,
                             std::span<uint8_t> read_buffer)
    : m_write_buffer(write_buffer)
    , m_read_buffer(read_buffer)
    , m_iodev {.api = &i2c_iodev_api, .data = &m_spec}
    , m_spec {.bus = bus, .addr = 0}
{
    __ASSERT(device_is_ready(bus), "I2C bus not ready");
}

bool
I2cZephyrBase::StartWriteRead(uint8_t address,
                              std::span<const uint8_t> write,
                              uint16_t read_length,
                              IEventNotifier& notifier)
{
    if ((write.empty() && read_length == 0) || write.size() > m_write_buffer.size() ||
        read_length > m_read_buffer.size() || m_state == State::kInProgress)
    {
        return false;
    }

    std::ranges::copy(write, m_write_buffer.begin());
    m_spec.addr = address;
    m_read_length = read_length;
    m_notifier = &notifier;

    const auto has_write = !write.empty();
    const auto has_read = read_length > 0;
    const auto n_sqes = (has_write ? 1u : 0u) + (has_read ? 1u : 0u) + 1u;
    std::array<rtio_sqe*, 3> sqes {};

    std::lock_guard lock(g_submit_mutex);
    if (rtio_sqe_acquire_array(&i2c_zephyr_rtio, n_sqes, sqes.data()) != 0)
    {
        return false;
    }

    auto sqe = sqes.begin();
    if (has_write)
    {
        rtio_sqe_prep_write(*sqe,
                            &m_iodev,
                            RTIO_PRIO_NORM,
                            m_write_buffer.data(),
                            static_cast<uint32_t>(write.size()),
                            nullptr);
        // Continued by the read, or ends the transfer
        (*sqe)->flags = has_read ? RTIO_SQE_TRANSACTION : RTIO_SQE_CHAINED;
        (*sqe)->iodev_flags = has_read ? 0 : RTIO_IODEV_I2C_STOP;
        ++sqe;
    }
    if (has_read)
    {
        rtio_sqe_prep_read(
            *sqe, &m_iodev, RTIO_PRIO_NORM, m_read_buffer.data(), read_length, nullptr);
        (*sqe)->flags = RTIO_SQE_CHAINED;
        (*sqe)->iodev_flags = RTIO_IODEV_I2C_STOP | (has_write ? RTIO_IODEV_I2C_RESTART : 0);
        ++sqe;
    }
    // Run with the transfer's result, also on failure. The result is passed there, so no
    // completion queue entries
    rtio_sqe_prep_callback_no_cqe(*sqe, &I2cZephyrBase::OnDone, this, nullptr);
    for (auto i = 0u; i < n_sqes - 1; i++)
    {
        sqes[i]->flags |= RTIO_SQE_NO_RESPONSE;
    }

    // Before the submit, which may complete at once (e.g., if the bus can't be resumed)
    m_state = State::kInProgress;
    rtio_submit(&i2c_zephyr_rtio, 0);

    return true;
}

std::expected<std::span<const uint8_t>, hal::II2c::Error>
I2cZephyrBase::ReceiveData()
{
    switch (m_state)
    {
    case State::kIdle:
        return std::unexpected(Error::kIdle);
    case State::kInProgress:
        return std::unexpected(Error::kInProgress);
    case State::kFailed:
        m_state = State::kIdle;
        return std::unexpected(Error::kTransferFailed);
    case State::kDone:
        break;
    }

    m_state = State::kIdle;
    return std::span<const uint8_t> {m_read_buffer.data(), m_read_length};
}

void
I2cZephyrBase::OnDone(rtio*, const rtio_sqe*, int result, void* arg)
{
    auto self = static_cast<I2cZephyrBase*>(arg);

    self->m_state = result < 0 ? State::kFailed : State::kDone;
    // Safe from threads too on Zephyr
    self->m_notifier->NotifyFromIsr();
}
