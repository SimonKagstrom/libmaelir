#include "rgb111_frame.hh"
#include "test.hh"

#include <random>
#include <vector>

namespace
{

// With a row number header, like a memory LCD
using Frame = Rgb111Frame<16, 32, 1>;
constexpr auto kHeight = 32;
// Rows with undefined contents
constexpr auto kUndefined = -1;

void
SetRowNumbers(Frame& frame)
{
    frame.SetHeaders([](auto y) { return Frame::Header {static_cast<uint8_t>(y)}; });
}

// Fill all bytes of a row with a tag
void
WriteTag(Frame& frame, int y, int tag)
{
    std::array<uint8_t, Frame::kPixelBytes> row;

    row.fill(tag);
    frame.WriteRgb111Rows(y, 1, row.data());
}

// Each row once, and the same as GetPixel() gives
void
ForEachRow(Frame& frame, std::span<const uint8_t> rows, auto&& on_row)
{
    REQUIRE(rows.size() % Frame::kRowBytes == 0);

    for (auto offset = 0u; offset < rows.size(); offset += Frame::kRowBytes)
    {
        const auto row = rows.subspan(offset).first<Frame::kRowBytes>();
        const auto y = row[0];

        REQUIRE(y < kHeight);

        auto same_pixels = true;
        for (auto x = 0u; x < 16; ++x)
        {
            same_pixels &= frame.GetPixel(x, y) == Frame::GetPixel(row, x);
        }
        REQUIRE(same_pixels);
        on_row(y, row[1]);
    }
}

// The tags of the rows, put in place by their headers like a display would
std::vector<int>
ScreenTags(Frame& frame)
{
    SetRowNumbers(frame);

    std::vector<int> out(kHeight, kUndefined);

    ForEachRow(frame, frame.GetData(), [&out](auto y, auto tag) {
        // Each row exactly once
        REQUIRE(out[y] == kUndefined);
        out[y] = tag;
    });

    return out;
}

// The rows to send, by their headers
std::vector<int>
ChangedRows(Frame& frame)
{
    std::vector<int> out;

    frame.ForEachChangedRows([&frame, &out](auto rows) {
        ForEachRow(frame, rows, [&out](auto y, auto) { out.push_back(y); });
    });
    std::ranges::sort(out);

    return out;
}

std::vector<int>
Range(int first, int end)
{
    std::vector<int> out;

    for (auto y = first; y < end; ++y)
    {
        out.push_back(y);
    }

    return out;
}

std::vector<int>
TaggedFrame(Frame& frame)
{
    std::vector<int> tags(kHeight);

    SetRowNumbers(frame);
    for (auto y = 0; y < kHeight; ++y)
    {
        tags[y] = y + 1;
        WriteTag(frame, y, tags[y]);
    }
    frame.ClearChangedRows();

    return tags;
}

// How shifting changes the rows, with the rows left behind undefined
void
ReferenceShift(std::vector<int>& tags, int y, int height, int distance)
{
    const auto moved = std::vector(tags.begin() + y, tags.begin() + y + height);
    const auto first = std::min(y, y + distance);
    const auto end = std::max(y + height, y + height + distance);

    std::fill(tags.begin() + first, tags.begin() + end, kUndefined);
    std::ranges::copy(moved, tags.begin() + y + distance);
}

void
CheckTags(const std::vector<int>& actual, const std::vector<int>& expected)
{
    for (auto y = 0; y < kHeight; ++y)
    {
        if (expected[y] != kUndefined)
        {
            INFO("row ", y);
            CHECK(actual[y] == expected[y]);
        }
    }
}

} // namespace

TEST_SUITE_BEGIN("rgb111_frame");

TEST_CASE("a new frame is black, and in order")
{
    Frame frame;

    SetRowNumbers(frame);
    CHECK(ChangedRows(frame).empty());
    CHECK(ScreenTags(frame) == std::vector<int>(kHeight, 0));

    const auto data = frame.GetData();
    for (auto y = 0; y < kHeight; ++y)
    {
        CHECK(data[y * Frame::kRowBytes] == y);
    }
}

TEST_CASE("pixels are packed in 3 bytes per 8")
{
    Frame frame;

    // The colors 0..7 in order, twice
    const auto row = std::array<uint8_t, Frame::kPixelBytes> {0x05, 0x39, 0x77, 0x05, 0x39, 0x77};
    SetRowNumbers(frame);
    frame.WriteRgb111Rows(3, 1, row.data());

    for (auto x = 0u; x < 16; ++x)
    {
        CHECK(frame.GetPixel(x, 3) == x % 8);
        CHECK(frame.GetPixel(x, 2) == 0);
        CHECK(frame.GetPixel(x, 4) == 0);
    }

    THEN("the row is changed until cleared")
    {
        CHECK(ChangedRows(frame) == std::vector {3});
        frame.ClearChangedRows();
        CHECK(ChangedRows(frame).empty());
    }
}

TEST_CASE("written rows are changed, even if they are the same as before")
{
    Frame frame;

    SetRowNumbers(frame);
    WriteTag(frame, 3, 0);
    WriteTag(frame, 4, 0);
    WriteTag(frame, 9, 0);

    CHECK(ChangedRows(frame) == std::vector {3, 4, 9});
}

TEST_CASE("RGB565 is converted by the top bit of each component")
{
    Frame frame;

    // Red, green, blue, all just below half, all at half, white, and twice black
    const auto colors = std::array<uint16_t, 8> {0xf800, 0x07e0, 0x001f, 0x7bef, 0x8410, 0xffff};
    const auto expected = std::array<uint32_t, 8> {0b100, 0b010, 0b001, 0, 0b111, 0b111, 0, 0};
    std::array<uint16_t, 32> rows {};
    std::ranges::copy(colors, rows.begin() + 16 + 8);

    SetRowNumbers(frame);
    frame.WriteRgb565Rows(5, 2, rows.data());

    CHECK(ChangedRows(frame) == std::vector {5, 6});
    for (auto x = 0u; x < 16; ++x)
    {
        CHECK(frame.GetPixel(x, 5) == 0);
        CHECK(frame.GetPixel(x, 6) == (x < 8 ? 0 : expected[x - 8]));
    }
}

TEST_CASE("the headers are kept when the pixels are written")
{
    Frame frame;

    frame.SetHeaders([](auto y) { return Frame::Header {static_cast<uint8_t>(0x80 | y)}; });
    WriteTag(frame, 7, 0x55);

    const auto data = frame.GetData();
    CHECK(data[7 * Frame::kRowBytes] == (0x80 | 7));
    CHECK(data[7 * Frame::kRowBytes + 1] == 0x55);
    CHECK(data[8 * Frame::kRowBytes] == (0x80 | 8));
    CHECK(data[8 * Frame::kRowBytes + 1] == 0);
}

TEST_CASE("shifted rows keep their contents, and are sent to their new place")
{
    Frame frame;
    auto expected = TaggedFrame(frame);
    std::vector<int> moved;

    SUBCASE("down, overlapping")
    {
        frame.ShiftRows(4, 10, 3);
        ReferenceShift(expected, 4, 10, 3);
        moved = Range(7, 17);
    }
    SUBCASE("up, overlapping")
    {
        frame.ShiftRows(10, 10, -4);
        ReferenceShift(expected, 10, 10, -4);
        moved = Range(6, 16);
    }
    SUBCASE("down, past the rows themselves")
    {
        frame.ShiftRows(0, 4, 20);
        ReferenceShift(expected, 0, 4, 20);
        moved = Range(20, 24);
    }
    SUBCASE("up, to the top from the bottom")
    {
        frame.ShiftRows(2, kHeight - 2, -2);
        ReferenceShift(expected, 2, kHeight - 2, -2);
        moved = Range(0, kHeight - 2);
    }

    CheckTags(ScreenTags(frame), expected);
    CHECK(ChangedRows(frame) == moved);

    AND_THEN("the pixels of a row are read by its place on screen")
    {
        std::vector<int> tags(kHeight);

        for (auto y = 0; y < kHeight; ++y)
        {
            const auto pixels = frame.GetRowPixels(y);

            tags[y] = std::ranges::all_of(pixels, [&](auto p) { return p == pixels[0]; })
                          ? pixels[0]
                          : kUndefined;
        }
        CheckTags(tags, expected);
    }
}

TEST_CASE("shifting nothing doesn't change the frame")
{
    Frame frame;
    const auto expected = TaggedFrame(frame);

    frame.ShiftRows(4, 10, 0);
    frame.ShiftRows(4, 0, 3);
    frame.ShiftRows(kHeight, 0, -3);

    CHECK(ScreenTags(frame) == expected);
    CHECK(ChangedRows(frame).empty());
}

TEST_CASE("random shifts and writes keep the rows in place, and the panel up to date")
{
    Frame frame;
    auto expected = TaggedFrame(frame);
    // What the display shows, which only the sent rows update
    auto panel = expected;
    auto next_tag = kHeight + 1;
    std::mt19937 rng(1234);

    auto random = [&rng](int min, int max) {
        return std::uniform_int_distribution<int>(min, max)(rng);
    };

    for (auto i = 0; i < 500; ++i)
    {
        // Sometimes several shifts before the rows are redrawn
        for (auto shifts = random(1, 3); shifts > 0; --shifts)
        {
            const auto height = random(0, kHeight);
            const auto y = random(0, kHeight - height);
            const auto distance = random(-y, kHeight - height - y);

            frame.ShiftRows(y, height, distance);
            ReferenceShift(expected, y, height, distance);
            CheckTags(ScreenTags(frame), expected);
        }

        // Redraw the rows left behind, and some others
        for (auto row = 0; row < kHeight; ++row)
        {
            if (expected[row] == kUndefined || random(0, 9) == 0)
            {
                expected[row] = next_tag++ % 256;
                WriteTag(frame, row, expected[row]);
            }
        }
        REQUIRE(ScreenTags(frame) == expected);

        // Flip
        frame.ForEachChangedRows([&frame, &panel](auto rows) {
            ForEachRow(frame, rows, [&panel](auto y, auto tag) { panel[y] = tag; });
        });
        frame.ClearChangedRows();
        REQUIRE(panel == expected);
    }
}

TEST_SUITE_END();
