#include "lamp_state_machine_base.hh"
#include "test.hh"

#include <string>
#include <vector>

namespace
{

struct LampData : LampStateMachineData
{
    struct On : LampStateMachineData::On
    {
        int entered {0};
    };
};

class LampSwitch : public LampStateMachineBase<LampSwitch, LampData>
{
public:
    void TurnOn()
    {
        m_on = true;
    }

    void TurnOff()
    {
        m_on = false;
    }

    // Would be done in OnActivated for a thread
    void DoRunStateMachine()
    {
        RunStateMachine();
    }

    std::vector<std::string> log;

private:
    friend LampStateMachineBase;

    Off::Next Evaluate(Off&)
    {
        if (m_on)
        {
            return State::kOn;
        }

        return kStay;
    }

    On::Next Evaluate(On&)
    {
        if (!m_on)
        {
            return State::kOff;
        }
        return kStay;
    }

    Dimmed::Next Evaluate(Dimmed&)
    {
        return kStay;
    }

    Broken::Next Evaluate(Broken&)
    {
        return kStay;
    }

    // Optional hooks, only for some states
    void Enter(On& on)
    {
        // Fresh state data on each entry
        on.entered++;
        log.push_back("Enter On " + std::to_string(on.entered));
    }

    void Exit(On& on)
    {
        // The same state data as in Enter()
        log.push_back("Exit On " + std::to_string(on.entered));
    }

    void Enter(Off&)
    {
        log.push_back("Enter Off");
    }

    void OnTransition(State from, State to)
    {
        log.push_back(std::string(StateName(from)) + " -> " + std::string(StateName(to)));
    }

    bool m_on {false};
};

} // namespace

TEST_SUITE_BEGIN("state_machine");

TEST_CASE("LampSwitch turns on and off correctly")
{
    LampSwitch lamp;
    lamp.DoRunStateMachine();
    CHECK(lamp.CurrentState() == LampSwitch::State::kOff);

    lamp.TurnOn();
    lamp.DoRunStateMachine();
    CHECK(lamp.CurrentState() == LampSwitch::State::kOn);

    lamp.TurnOff();
    lamp.DoRunStateMachine();
    CHECK(lamp.CurrentState() == LampSwitch::State::kOff);
}

TEST_CASE("the optional functions are called when they exist")
{
    LampSwitch lamp;

    lamp.DoRunStateMachine();
    lamp.TurnOn();
    lamp.DoRunStateMachine();
    lamp.TurnOff();
    lamp.DoRunStateMachine();
    lamp.TurnOn();
    lamp.DoRunStateMachine();

    CHECK(lamp.log == std::vector<std::string> {
                          "GeneratedInitial -> Off",
                          "Enter Off",
                          "Off -> On",
                          "Enter On 1",
                          "Exit On 1",
                          "On -> Off",
                          "Enter Off",
                          "Off -> On",
                          "Enter On 1",
                      });
}

TEST_SUITE_END();
