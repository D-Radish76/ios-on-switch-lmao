// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeScanout.h's native_legacy_block_copy_columns, the debug status strip: the columns it writes are the ones a full
// native_legacy_block_copy writes, and no other byte of the surface changes.
#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../NativeScanout.h"
#include "bazel/testing/source_text.h"

namespace {
constexpr uint32_t kWidth = kNativeBlockWidth, kHeight = kNativeBlockHeight;
constexpr uint64_t kStride = kWidth * 4;

struct Surface {
    explicit Surface(unsigned char fill)
    {
        bytes = static_cast<unsigned char *>(std::aligned_alloc(kNativeBlockGob, kNativeBlockBytes));
        memset(bytes, fill, kNativeBlockBytes);
    }
    ~Surface()
    {
        free(bytes);
    }
    unsigned char *bytes;
};

std::vector<uint32_t> Frame(uint32_t seed)
{
    std::vector<uint32_t> frame(static_cast<size_t>(kWidth) * kHeight);
    for (size_t i = 0; i < frame.size(); ++i)
        frame[i] = static_cast<uint32_t>(i * 2654435761u) ^ seed;
    return frame;
}

std::vector<uint32_t> Band(const std::vector<uint32_t> &frame, uint32_t first, uint32_t columns)
{
    std::vector<uint32_t> band(static_cast<size_t>(columns) * kHeight);
    for (uint32_t y = 0; y < kHeight; ++y)
        memcpy(&band[static_cast<size_t>(y) * columns], &frame[static_cast<size_t>(y) * kWidth + first], columns * 4);
    return band;
}
}  // namespace

TEST(NativeScanoutColumns, SurfaceIsPortraitNative)
{
    EXPECT_EQ(kWidth, 720u);
    EXPECT_EQ(kHeight, 1280u);
}

TEST(NativeScanoutColumns, TheBandIsTheSameBytesAFullCopyWrites)
{
    const std::vector<uint32_t> frame = Frame(1), other = Frame(2);
    Surface full(0), covered(0);
    ASSERT_TRUE(native_legacy_block_copy(full.bytes, kNativeBlockBytes, frame.data(), frame.size() * 4, kStride, kWidth,
                                         kHeight));
    ASSERT_TRUE(native_legacy_block_copy(covered.bytes, kNativeBlockBytes, other.data(), other.size() * 4, kStride,
                                         kWidth, kHeight));
    const std::vector<uint32_t> band = Band(frame, 592, 112);
    ASSERT_TRUE(native_legacy_block_copy_columns(covered.bytes, kNativeBlockBytes, band.data(), 112 * 4, 592, 112));
    size_t fromFull = 0, fromOther = 0;
    for (uint32_t y = 0; y < kHeight; ++y) {
        for (uint32_t x = 0; x < kWidth; ++x) {
            const uint64_t gob = (y / 8 / kNativeBlockGobs) * kNativeBlockRow + (x / 16) * kNativeBlockColumn +
                                 (y / 8 % kNativeBlockGobs) * kNativeBlockGob;
            const uint64_t bx = (x % 16) * 4, by = y % 8;
            const uint64_t inGob = ((bx & 32) << 3) | ((by & 6) << 5) | ((bx & 16) << 1) | ((by & 1) << 4) | (bx & 15);
            const uint64_t at = gob + inGob;
            const bool inBand = x >= 592 && x < 704;
            const unsigned char *want = (inBand ? full.bytes : covered.bytes) + at;
            if (memcmp(covered.bytes + at, want, 4) != 0)
                ++fromOther;
            if (inBand && memcmp(covered.bytes + at, full.bytes + at, 4) == 0)
                ++fromFull;
        }
    }
    EXPECT_EQ(fromOther, 0u);
    EXPECT_EQ(fromFull, 112u * kHeight);
}

TEST(NativeScanoutColumns, NoByteOutsideTheBandChanges)
{
    const std::vector<uint32_t> frame = Frame(3);
    Surface before(0xA5), after(0xA5);
    const std::vector<uint32_t> band = Band(frame, 592, 112);
    ASSERT_TRUE(native_legacy_block_copy_columns(after.bytes, kNativeBlockBytes, band.data(), 112 * 4, 592, 112));
    uint64_t changed = 0;
    for (uint64_t i = 0; i < kNativeBlockBytes; ++i)
        changed += before.bytes[i] != after.bytes[i];
    EXPECT_GT(changed, 0u);
    EXPECT_LE(changed, 112u * kHeight * 4);
    for (uint64_t block = 0; block < kNativeBlockBytes / kNativeBlockColumn; ++block) {
        const uint64_t column = block % (kNativeBlockStride / 64);
        if (column >= 592 / 16 && column < 704 / 16)
            continue;
        for (uint64_t i = 0; i < kNativeBlockColumn; ++i)
            ASSERT_EQ(after.bytes[block * kNativeBlockColumn + i], 0xA5);
    }
}

TEST(NativeScanoutColumns, WholeSurfaceBandEqualsAFullCopy)
{
    const std::vector<uint32_t> frame = Frame(4);
    Surface full(0), band(0);
    ASSERT_TRUE(native_legacy_block_copy(full.bytes, kNativeBlockBytes, frame.data(), frame.size() * 4, kStride, kWidth,
                                         kHeight));
    ASSERT_TRUE(native_legacy_block_copy_columns(band.bytes, kNativeBlockBytes, frame.data(), kStride, 0, kWidth));
    EXPECT_EQ(memcmp(full.bytes, band.bytes, kNativeBlockBytes), 0);
}

TEST(NativeScanoutColumns, RefusesWhatIsNotWholeGobsOrInsideTheSurface)
{
    const std::vector<uint32_t> frame = Frame(5);
    const std::vector<uint32_t> band = Band(frame, 592, 112);
    Surface surface(0);
    EXPECT_FALSE(native_legacy_block_copy_columns(surface.bytes, kNativeBlockBytes, band.data(), 112 * 4, 593, 112));
    EXPECT_FALSE(native_legacy_block_copy_columns(surface.bytes, kNativeBlockBytes, band.data(), 112 * 4, 592, 100));
    EXPECT_FALSE(native_legacy_block_copy_columns(surface.bytes, kNativeBlockBytes, band.data(), 112 * 4, 640, 112));
    EXPECT_FALSE(native_legacy_block_copy_columns(surface.bytes, kNativeBlockBytes, band.data(), 112 * 4, 592, 0));
    EXPECT_FALSE(native_legacy_block_copy_columns(surface.bytes, kNativeBlockBytes, band.data(), 100 * 4, 592, 112));
    EXPECT_FALSE(native_legacy_block_copy_columns(surface.bytes, kNativeBlockBytes - 1, band.data(), 112 * 4, 592, 112));
    EXPECT_FALSE(native_legacy_block_copy_columns(surface.bytes + 16, kNativeBlockBytes, band.data(), 112 * 4, 592, 112));
    EXPECT_FALSE(native_legacy_block_copy_columns(nullptr, kNativeBlockBytes, band.data(), 112 * 4, 592, 112));
    EXPECT_FALSE(native_legacy_block_copy_columns(surface.bytes, kNativeBlockBytes, nullptr, 112 * 4, 592, 112));
}

TEST(NativeScanoutColumns, TheStripIsDebugOnlyInTheHeaderAndTheDriver)
{
    const std::string header = switch_ios::test::SourceText("../NativeScanout.h");
    const size_t function = header.find("native_legacy_block_copy_columns(");
    ASSERT_NE(function, std::string::npos);
    const size_t guard = header.rfind("#if (defined(DEVELOPMENT) && DEVELOPMENT) || (defined(DEBUG) && DEBUG)", function);
    ASSERT_NE(guard, std::string::npos);
    EXPECT_EQ(header.find("#endif", guard) > function, true);

    const std::string driver = switch_ios::test::SourceText("../NativeLegacyDisplay.cpp");
    const size_t call = driver.find("switch_boot_panel_band(");
    ASSERT_NE(call, std::string::npos);
    const size_t open = driver.rfind("#if (defined(DEVELOPMENT) && DEVELOPMENT) || (defined(DEBUG) && DEBUG)", call);
    ASSERT_NE(open, std::string::npos);
    EXPECT_LT(driver.find("#endif", open), driver.find("#endif", call) + 1);
    EXPECT_EQ(driver.find("#endif", open) > call, true);
}
