#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../../examples/companion_radio/AtomicFileCommit.h"
#include "../../src/helpers/stm32/InternalFlashFormat.h"

static const size_t kContactRecordSize = 152;

// ExtraFS(0xD4000, 0x19000, 128) on nRF52 companion builds.
static const size_t kNrf52ExtraFsBytes = 0x19000;
static const size_t kNrf52ExtraFsBlock = 128;
static const size_t kNrf52MaxBlobRecs = 100;

// BlobRec in DataStore.cpp: timestamp + 7-byte key + len + advert payload.
static const size_t kBlobRecBytes =
    4 + 7 + 1 + (2 + 32 + 32 + 4 + 64 + 32);  // 178
static const size_t kChannelRecordSize = 68;

struct MemFS;

struct MemFile {
  MemFS* fs = nullptr;
  std::string name;
  bool valid = false;
  bool closed = false;

  explicit operator bool() const { return valid && !closed; }

  size_t write(const uint8_t* data, size_t n);
  size_t write(uint8_t ch) { return write(&ch, 1); }
  void close() {
    closed = true;
    valid = false;
  }
};

struct MemFS {
  std::map<std::string, std::string> files;
  size_t max_bytes = SIZE_MAX;
  bool fail_next_rename = false;
  int open_write_count = 0;

  size_t used() const {
    size_t n = 0;
    for (const auto& kv : files) n += kv.second.size();
    return n;
  }

  bool exists(const char* name) const { return files.count(name) > 0; }

  bool remove(const char* name) { return files.erase(name) > 0; }

  bool rename(const char* from, const char* to) {
    if (fail_next_rename) {
      fail_next_rename = false;
      return false;
    }
    auto it = files.find(from);
    if (it == files.end()) return false;
    if (files.find(to) != files.end()) return false;
    files[to] = std::move(it->second);
    files.erase(it);
    return true;
  }

  MemFile openWrite(const char* name) {
    open_write_count++;
    remove(name);
    files[name] = std::string();
    MemFile file;
    file.fs = this;
    file.name = name;
    file.valid = true;
    return file;
  }
};

size_t MemFile::write(const uint8_t* data, size_t n) {
  if (!valid || closed || fs == nullptr) return 0;
  const size_t used = fs->used();
  const size_t room = used >= fs->max_bytes ? 0 : fs->max_bytes - used;
  const size_t w = n < room ? n : room;
  fs->files[name].append(reinterpret_cast<const char*>(data), w);
  return w;
}

static MemFile openWrite(MemFS* fs, const char* name) { return fs->openWrite(name); }

static std::string contactsPayload(size_t count, uint8_t fill) {
  return std::string(count * kContactRecordSize, static_cast<char>(fill));
}

static bool writePayload(MemFile& file, const std::string& payload) {
  const auto n = file.write(reinterpret_cast<const uint8_t*>(payload.data()), payload.size());
  return n == payload.size();
}

// Same order DataStore::loadContacts uses: live file first, then .bak, and
// only a whole number of records counts as a complete copy.
static const char* pickContactsFile(MemFS* fs) {
  auto complete = [&](const char* name) {
    if (!fs->exists(name)) return false;
    return isWholeRecordFile(fs->files[name].size(), kContactRecordSize);
  };
  if (complete("/contacts3")) return "/contacts3";
  if (complete("/contacts3.bak")) return "/contacts3.bak";
  return nullptr;
}

static size_t blocksFor(size_t bytes, size_t block) {
  return (bytes + block - 1) / block;
}

// Contact copies share the volume with a pre-allocated advert blob file,
// a channels file, and LittleFS superblock/directory blocks.
static size_t maxContactsForCopies(size_t fs_bytes, size_t block, size_t blob_bytes,
                                   size_t channel_bytes, size_t metadata_blocks,
                                   int copies) {
  const size_t reserved_blocks =
      blocksFor(blob_bytes, block) + blocksFor(channel_bytes, block) + metadata_blocks;
  const size_t total_blocks = fs_bytes / block;
  if (reserved_blocks >= total_blocks) return 0;
  const size_t contact_blocks = total_blocks - reserved_blocks;
  const size_t blocks_per_copy = contact_blocks / static_cast<size_t>(copies);
  return (blocks_per_copy * block) / kContactRecordSize;
}

TEST(Stm32BlankFlash, ErasedRegionIsBlankAndFormats) {
  uint8_t region[64];
  std::memset(region, 0xFF, sizeof(region));
  EXPECT_TRUE(stm32FlashRegionIsBlank(region, sizeof(region)));
  EXPECT_TRUE(stm32ShouldFormatUnmountedVolume(region, sizeof(region), 32));
}

TEST(Stm32BlankFlash, ProgrammedByteWithoutMagicFormats) {
  uint8_t region[64];
  std::memset(region, 0xFF, sizeof(region));
  region[0] = 0x00;
  EXPECT_FALSE(stm32FlashRegionIsBlank(region, sizeof(region)));
  EXPECT_FALSE(stm32SuperblockHasMagic(region, sizeof(region), 32));
  EXPECT_TRUE(stm32ShouldFormatUnmountedVolume(region, sizeof(region), 32));
}

TEST(Stm32BlankFlash, MagicWithManyProgrammedBlocksDoesNotFormat) {
  uint8_t region[16 * 8];
  std::memset(region, 0xFF, sizeof(region));
  std::memcpy(region + 8, "littlefs", 8);
  for (size_t b = 1; b < 8; b++) region[b * 16] = 0x11;
  EXPECT_TRUE(stm32SuperblockHasMagic(region, sizeof(region), 16));
  EXPECT_EQ(8u, stm32CountProgrammedBlocks(region, sizeof(region), 16));
  EXPECT_FALSE(stm32ShouldFormatUnmountedVolume(region, sizeof(region), 16));
}

TEST(Stm32BlankFlash, MagicWithFormatFootprintStillFormats) {
  uint8_t region[8 * 16];
  std::memset(region, 0xFF, sizeof(region));
  std::memcpy(region, "littlefs", 8);
  for (size_t b = 0; b < 4; b++) region[b * 16] = 0x22;
  EXPECT_TRUE(stm32ShouldFormatUnmountedVolume(region, sizeof(region), 16));
}

TEST(Stm32BlankFlash, TrailingCorruptionWithoutMagicFormats) {
  uint8_t region[256];
  std::memset(region, 0xFF, sizeof(region));
  region[255] = 0xA5;
  EXPECT_FALSE(stm32FlashRegionIsBlank(region, sizeof(region)));
  EXPECT_TRUE(stm32ShouldFormatUnmountedVolume(region, sizeof(region), 64));
}

TEST(Stm32BlankFlash, NullRegionIsNotBlank) {
  EXPECT_FALSE(stm32FlashRegionIsBlank(nullptr, 32));
  EXPECT_FALSE(stm32ShouldFormatUnmountedVolume(nullptr, 32, 32));
}

TEST(AtomicCommit, RemovesBakImmediatelyAfterSuccessfulSwap) {
  MemFS fs;
  fs.files["/contacts3"] = contactsPayload(4, 0x11);

  const std::string next = contactsPayload(4, 0x22);
  ASSERT_TRUE(saveReplacingOrInPlace(
      &fs, "/contacts3", "/contacts3.tmp", "/contacts3.bak", openWrite,
      [&](MemFile& file) { return writePayload(file, next); }));

  EXPECT_TRUE(fs.exists("/contacts3"));
  EXPECT_FALSE(fs.exists("/contacts3.bak"));
  EXPECT_FALSE(fs.exists("/contacts3.tmp"));
  EXPECT_EQ(next, fs.files["/contacts3"]);
  EXPECT_EQ(1, fs.open_write_count);
}

TEST(AtomicCommit, DropsLeftoverBakBeforeWritingTmp) {
  MemFS fs;
  const std::string live = contactsPayload(3, 0x31);
  const std::string leftover = contactsPayload(3, 0x30);
  const std::string next = contactsPayload(3, 0x32);
  fs.files["/contacts3"] = live;
  fs.files["/contacts3.bak"] = leftover;
  // Room for live + tmp, but not live + leftover bak + tmp.
  fs.max_bytes = live.size() + next.size();

  ASSERT_TRUE(saveReplacingOrInPlace(
      &fs, "/contacts3", "/contacts3.tmp", "/contacts3.bak", openWrite,
      [&](MemFile& file) { return writePayload(file, next); }));

  EXPECT_EQ(next, fs.files["/contacts3"]);
  EXPECT_FALSE(fs.exists("/contacts3.bak"));
  EXPECT_FALSE(fs.exists("/contacts3.tmp"));
  EXPECT_EQ(1, fs.open_write_count);
}

TEST(AtomicCommit, InterruptedSwapKeepsBakForLoad) {
  MemFS fs;
  const std::string previous = contactsPayload(5, 0x41);
  const std::string incoming = contactsPayload(5, 0x42);
  fs.files["/contacts3"] = previous;
  fs.files["/contacts3.tmp"] = incoming;

  ASSERT_TRUE(fs.rename("/contacts3", "/contacts3.bak"));
  // Power lost before tmp was renamed to live.
  EXPECT_FALSE(fs.exists("/contacts3"));
  EXPECT_TRUE(fs.exists("/contacts3.bak"));
  EXPECT_TRUE(fs.exists("/contacts3.tmp"));

  const char* loaded = pickContactsFile(&fs);
  ASSERT_NE(nullptr, loaded);
  EXPECT_STREQ("/contacts3.bak", loaded);
  EXPECT_EQ(previous, fs.files[loaded]);
}

TEST(AtomicCommit, TruncatedLiveFallsBackToBak) {
  MemFS fs;
  fs.files["/contacts3"] = contactsPayload(2, 0x51).substr(0, kContactRecordSize + 10);
  fs.files["/contacts3.bak"] = contactsPayload(2, 0x50);

  EXPECT_FALSE(isWholeRecordFile(fs.files["/contacts3"].size(), kContactRecordSize));
  const char* loaded = pickContactsFile(&fs);
  ASSERT_NE(nullptr, loaded);
  EXPECT_STREQ("/contacts3.bak", loaded);
}

TEST(AtomicCommit, NextSaveAfterInterruptedSwapStillRecoversThenReplaces) {
  MemFS fs;
  const std::string previous = contactsPayload(2, 0x61);
  const std::string stale_tmp = contactsPayload(2, 0x00);
  const std::string next = contactsPayload(2, 0x62);
  fs.files["/contacts3.bak"] = previous;
  fs.files["/contacts3.tmp"] = stale_tmp;

  ASSERT_TRUE(saveReplacingOrInPlace(
      &fs, "/contacts3", "/contacts3.tmp", "/contacts3.bak", openWrite,
      [&](MemFile& file) { return writePayload(file, next); }));

  EXPECT_EQ(next, fs.files["/contacts3"]);
  EXPECT_FALSE(fs.exists("/contacts3.bak"));
  EXPECT_FALSE(fs.exists("/contacts3.tmp"));
}

TEST(AtomicCommit, LowSpaceFallsBackToInPlaceAndCleansTmp) {
  MemFS fs;
  const std::string previous = contactsPayload(6, 0x71);
  const std::string next = contactsPayload(6, 0x72);
  fs.files["/contacts3"] = previous;
  // One copy fits; two copies do not.
  fs.max_bytes = previous.size() + 40;

  ASSERT_TRUE(saveReplacingOrInPlace(
      &fs, "/contacts3", "/contacts3.tmp", "/contacts3.bak", openWrite,
      [&](MemFile& file) { return writePayload(file, next); }));

  EXPECT_EQ(next, fs.files["/contacts3"]);
  EXPECT_FALSE(fs.exists("/contacts3.tmp"));
  EXPECT_FALSE(fs.exists("/contacts3.bak"));
  EXPECT_EQ(2, fs.open_write_count);
}

TEST(AtomicCommit, FailedInPlaceKeepsBakForRecovery) {
  MemFS fs;
  const std::string previous = contactsPayload(4, 0x81);
  fs.files["/contacts3.bak"] = previous;
  // No live file: previous swap was interrupted. Not enough room for a new copy.
  fs.max_bytes = previous.size();

  const std::string next = contactsPayload(4, 0x82);
  EXPECT_FALSE(saveReplacingOrInPlace(
      &fs, "/contacts3", "/contacts3.tmp", "/contacts3.bak", openWrite,
      [&](MemFile& file) { return writePayload(file, next); }));

  EXPECT_FALSE(fs.exists("/contacts3.tmp"));
  EXPECT_TRUE(fs.exists("/contacts3.bak"));
  EXPECT_EQ(previous, fs.files["/contacts3.bak"]);
  size_t live_size = 0;
  if (fs.exists("/contacts3")) live_size = fs.files["/contacts3"].size();
  EXPECT_FALSE(isWholeRecordFile(live_size, kContactRecordSize));
  const char* loaded = pickContactsFile(&fs);
  ASSERT_NE(nullptr, loaded);
  EXPECT_STREQ("/contacts3.bak", loaded);
}

TEST(AtomicCommit, EmptyLiveDoesNotHideBak) {
  MemFS fs;
  fs.files["/contacts3"] = "";
  fs.files["/contacts3.bak"] = contactsPayload(1, 0xA1);
  const char* loaded = pickContactsFile(&fs);
  ASSERT_NE(nullptr, loaded);
  EXPECT_STREQ("/contacts3.bak", loaded);
}

TEST(AtomicCommit, RenameFailureDuringSwapRestoresBakAndFallsBack) {
  MemFS fs;
  const std::string previous = contactsPayload(2, 0x91);
  const std::string next = contactsPayload(2, 0x92);
  fs.files["/contacts3"] = previous;
  fs.fail_next_rename = true;

  ASSERT_TRUE(saveReplacingOrInPlace(
      &fs, "/contacts3", "/contacts3.tmp", "/contacts3.bak", openWrite,
      [&](MemFile& file) { return writePayload(file, next); }));

  EXPECT_EQ(next, fs.files["/contacts3"]);
  EXPECT_FALSE(fs.exists("/contacts3.tmp"));
  EXPECT_EQ(2, fs.open_write_count);
}

TEST(ContactCapacity, BlockEstimateIsOptimisticOnStm32) {
  // This estimate ignores identity, prefs, and LittleFS v1 metadata pairs.
  // Real numbers come from test_stm32_lfs_format using the on-disk littlefs.
  const size_t nrf_blobs = kNrf52MaxBlobRecs * kBlobRecBytes;
  const size_t nrf_channels = 40 * kChannelRecordSize;
  const size_t nrf_2 = maxContactsForCopies(kNrf52ExtraFsBytes, kNrf52ExtraFsBlock, nrf_blobs,
                                            nrf_channels, 16, 2);
  EXPECT_NEAR(static_cast<double>(nrf_2), 260.0, 20.0);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
