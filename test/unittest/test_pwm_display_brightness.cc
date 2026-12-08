#include "hal/mock/mock_pwm.hh"
#include "pwm_display_brightness.hh"
#include "test.hh"

TEST_SUITE_BEGIN("pwm_display_brightness");

SCENARIO("the brightness is set as the PWM duty cycle")
{
    MockPwm pwm;
    PwmDisplayBrightness brightness(pwm);

    WHEN("a brightness within 0-100% is set")
    {
        THEN("it's used as the duty cycle")
        {
            REQUIRE_CALL(pwm, SetDutyCycle(0));
            REQUIRE_CALL(pwm, SetDutyCycle(42));
            REQUIRE_CALL(pwm, SetDutyCycle(100));

            brightness.SetBrightness(0);
            brightness.SetBrightness(42);
            brightness.SetBrightness(100);
        }
    }

    WHEN("a brightness above 100% is set")
    {
        THEN("the duty cycle is 100%")
        {
            REQUIRE_CALL(pwm, SetDutyCycle(100));

            brightness.SetBrightness(255);
        }
    }
}

TEST_SUITE_END();
