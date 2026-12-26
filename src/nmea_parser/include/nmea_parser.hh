#pragma once

#include "hal/i_gps.hh"
#include "nmea_parser_state_machine_base.hh"

#include <etl/string.h>
#include <optional>
#include <string_view>

class NmeaParser : public NmeaParserStateMachineBase<NmeaParser>
{
public:
    // Return the data from all valid GGA, RMC and VTG sentences completed by this call, where
    // later sentences override earlier ones. Speed is in knots, heading in degrees. The UTC
    // comes from RMC only, in whole seconds, and dates before kMinimumYear are dropped. The
    // altitude and HDOP come from GGA only
    std::optional<hal::RawGpsData> PushData(std::string_view data);

    // GPS modules hit by the week number rollover report dates 1024 weeks (~20 years) too early
    static constexpr auto kMinimumYear = 2025;

private:
    friend NmeaParserStateMachineBase;

    // NmeaParserStateMachineBase, see nmea_parser_state_machine.md
    WaitForDollar::Next Evaluate(WaitForDollar&);
    Sentence::Next Evaluate(Sentence&);
    Checksum0::Next Evaluate(Checksum0&);
    Checksum1::Next Evaluate(Checksum1&);
    EndOfLine::Next Evaluate(EndOfLine&);
    Complete::Next Evaluate(Complete&);

    void Exit(WaitForDollar&);
    void Exit(Sentence&);
    void Exit(Checksum0&);
    void Exit(Checksum1&);
    void Exit(EndOfLine&);
    void Enter(Complete&);

    // The next character, without consuming it
    std::optional<char> PeekChar() const;
    char ConsumeChar();

    std::string_view SentenceView() const;

    // The comma-separated fields of a sentence
    class Fields;

    void ParseSentence(std::string_view sentence);
    void ParseGga(const Fields& fields);
    void ParseRmc(const Fields& fields);
    void ParseVtg(const Fields& fields);

    void Merge(const hal::RawGpsData& data);

    std::optional<char> m_next_char;
    // The characters between $ and *. NMEA limits sentences to 82 characters, but allow some
    // slack for receivers which don't care
    etl::string<128> m_sentence;
    uint8_t m_checksum {0};

    std::optional<hal::RawGpsData> m_pending_data;
};
