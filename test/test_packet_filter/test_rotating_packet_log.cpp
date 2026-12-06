#include <gtest/gtest.h>
#define LOG_ALWAYS 1
#include "../../examples/simple_repeater/RotatingPacketLog.h"

TEST(RotatingPacketLogTest, WrapsOnWholeRecordsAndRejectsExpiredIds) {
  NativeFS fs;
  RotatingPacketLog log;
  log.begin(&fs);
  EXPECT_FALSE(log.always());
  ASSERT_TRUE(log.setAlways(true));
  std::string record(127, 'a');
  record += '\n';
  uint32_t size; size_t n; char page[17];
  const int perFile = (LOG_ALWAYS_FILESIZE-8)/record.size();
  const uint32_t newest = LOG_ALWAYS_FILECOUNT + 1;
  for (int i = 0; i < perFile*LOG_ALWAYS_FILECOUNT+1; ++i) ASSERT_TRUE(log.append(record.data(), record.size()));
  EXPECT_EQ(log.newest(), newest);
  EXPECT_FALSE(log.read(1, 0, page, sizeof(page), size, n));
  ASSERT_TRUE(log.read(2, 127, page, sizeof(page), size, n));
  EXPECT_EQ(size, perFile*record.size());
  EXPECT_EQ(n, sizeof(page)); EXPECT_EQ(page[0], '\n');
  EXPECT_LE(fs.files["/pktlog01"].size(), LOG_ALWAYS_FILESIZE);
  EXPECT_EQ(fs.files.size(), LOG_ALWAYS_FILECOUNT+1u);
  EXPECT_FALSE(log.read(newest, 129, page, sizeof(page), size, n));
  RotatingPacketLog reboot;
  reboot.begin(&fs);
  EXPECT_TRUE(reboot.always());
  EXPECT_EQ(reboot.newest(), newest);
  ASSERT_TRUE(reboot.setAlways(false));
  RotatingPacketLog adhoc;
  adhoc.begin(&fs);
  EXPECT_FALSE(adhoc.always());
  EXPECT_TRUE(adhoc.read(2, perFile*record.size(), page, sizeof(page), size, n)); EXPECT_EQ(n, 0u);
  ASSERT_TRUE(adhoc.clear());
  EXPECT_FALSE(adhoc.read(newest, 0, page, sizeof(page), size, n));
  EXPECT_TRUE(adhoc.append("a\n", 2)); EXPECT_EQ(adhoc.newest(), newest+1);
}

TEST(RotatingPacketLogTest, RecoversPartialFileAndPreservesAdhocCapture) {
  NativeFS fs;
  fs.files["/packet_log"] = {'o','l','d','\n'};
  RotatingPacketLog log; log.begin(&fs);
  fs.fail_write = true; EXPECT_FALSE(log.setAlways(true)); EXPECT_FALSE(log.always());
  fs.fail_write = false;
  ASSERT_TRUE(log.setAlways(true));
  ASSERT_TRUE(log.append("first\n", 6));
  fs.files["/pktlog00"].pop_back(); // Lost trailing newline during power failure.
  fs.files["/pktlog01"] = {7, 9};  // An interrupted slot header.
  RotatingPacketLog reboot; reboot.begin(&fs);
  ASSERT_TRUE(reboot.append("next\n", 5)); EXPECT_EQ(reboot.newest(), 2u);
  uint32_t size; size_t n; char page[8];
  ASSERT_TRUE(reboot.read(0, 0, page, sizeof(page), size, n));
  EXPECT_EQ(std::string(page,n), "old\n");
  EXPECT_FALSE(reboot.append(page, LOG_ALWAYS_FILESIZE));
}

TEST(PacketLogDetailTest, IndependentLevelSurvivesRebootAndDefaultsToInfo) {
  NativeFS fs;
  PacketLogFlag level{"/log_debug"};
  level.load(&fs);
  EXPECT_FALSE(level.get());
  fs.fail_write = true;
  EXPECT_FALSE(level.set(&fs, true));
  EXPECT_FALSE(level.get());
  fs.fail_write = false;
  ASSERT_TRUE(level.set(&fs, true));
  RotatingPacketLog adhoc; adhoc.begin(&fs);
  EXPECT_FALSE(adhoc.always());
  PacketLogFlag reboot{"/log_debug"};
  reboot.load(&fs);
  EXPECT_TRUE(reboot.get());
  ASSERT_TRUE(adhoc.setAlways(true));
  ASSERT_TRUE(reboot.set(&fs, false));
  level.load(&fs);
  EXPECT_FALSE(level.get());
  EXPECT_TRUE(adhoc.always());
}

TEST(PacketLogDetailTest, WritesEveryRadioByteAtFullAndMinimumSlotSizes) {
  uint8_t raw[MAX_TRANS_UNIT];
  std::string expected;
  for (size_t i = 0; i < sizeof(raw); ++i) {
    raw[i] = (uint8_t)(i * 17);
    char pair[3];
    snprintf(pair, sizeof(pair), "%02X", raw[i]);
    expected += pair;
  }
  PacketLogFrame frame;
  frame.capture(raw, sizeof(raw));
  memset(raw, 0, sizeof(raw));  // The radio buffer goes out of scope before TX completes.
  for (size_t limit : {size_t(248), size_t(PacketLogFrame::lineCapacity)}) {
    char line[PacketLogFrame::lineCapacity] = "TX, len=255";
    std::string result;
    size_t lines = 0;
    frame.write(line, strlen(line), limit, [&](const char* data, size_t len) {
      std::string part(data, len);
      EXPECT_LE(len, limit);
      EXPECT_EQ(part.back(), '\n');
      std::string prefix = lines++ ? "  raw+" + std::to_string(result.size()/2) + "=" : "TX, len=255 raw=";
      EXPECT_EQ(part.substr(0, prefix.size()), prefix);
      result += part.substr(prefix.size(), part.size()-prefix.size()-1);
      return true;
    });
    EXPECT_EQ(result, expected);
    EXPECT_EQ(lines == 1, limit == PacketLogFrame::lineCapacity);
  }
}
