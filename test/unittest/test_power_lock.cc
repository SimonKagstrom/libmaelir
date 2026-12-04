#include "hal/mock/mock_power_control.hh"
#include "hal/mock/mock_uart.hh"
#include "power_lock.hh"
#include "test.hh"

namespace
{

using MockPowerUart = MockPowerControlMixin<MockUartMixin<hal::WithPowerControl<hal::IUart>>>;

} // namespace

TEST_SUITE_BEGIN("power_lock");

TEST_CASE_TEMPLATE("a power lock resumes and suspends the object",
                   Lock,
                   UniquePowerLock<hal::IUart>,
                   SharedPowerLock<hal::IUart>)
{
    MockPowerUart uart;
    Lock power(uart);

    WHEN("it's locked")
    {
        // Suspend on scope exit
        ALLOW_CALL(uart, Suspend());
        REQUIRE_CALL(uart, Resume());
        auto handle = power.Lock();
        REQUIRE(handle);

        THEN("the underlying object is accessible")
        {
            REQUIRE_CALL(uart, Write(_));
            handle->Write({});
        }

        THEN("it's suspended when the handle is released")
        {
            REQUIRE_CALL(uart, Suspend());
            handle.reset();
        }
    }
}

TEST_CASE_TEMPLATE("a power lock handle can be moved and default-constructed",
                   Lock,
                   UniquePowerLock<hal::IUart>,
                   SharedPowerLock<hal::IUart>)
{
    MockPowerUart uart;
    Lock power(uart);

    PowerLockHandle<hal::IUart> holder;
    REQUIRE(!holder);

    REQUIRE_CALL(uart, Resume());
    holder = power.Lock();

    REQUIRE_CALL(uart, Suspend());
    auto moved = std::move(holder);
    REQUIRE(!holder);
    moved.reset();
}

TEST_CASE("a unique power lock can be locked again after release")
{
    MockPowerUart uart;
    UniquePowerLock<hal::IUart> power(uart);

    REQUIRE_CALL(uart, Resume()).TIMES(2);
    REQUIRE_CALL(uart, Suspend()).TIMES(2);

    power.Lock().reset();
    power.Lock().reset();
}

TEST_CASE("multiple shared power lock handles keep the object resumed until the last is released")
{
    MockPowerUart uart;
    SharedPowerLock<hal::IUart> power(uart);

    REQUIRE_CALL(uart, Resume());
    auto first = power.Lock();
    auto second = power.Lock();

    first.reset();

    REQUIRE_CALL(uart, Suspend());
    second.reset();
}

TEST_SUITE_END();
