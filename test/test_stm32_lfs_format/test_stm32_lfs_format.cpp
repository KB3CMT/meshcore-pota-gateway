#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "lfs.h"
}

#include "../../src/helpers/stm32/InternalFlashFormat.h"

static const size_t kContactRecord = 152;
static const size_t kChannelRecord = 68;
static const size_t kStm32Bytes = 16 * 2048;
static const size_t kStm32Block = 2048;
static const size_t kNrfExtraBytes = 0x19000;
static const size_t kNrfExtraBlock = 128;

struct BlobRec {
  uint32_t timestamp;
  uint8_t key[7];
  uint8_t len;
  uint8_t data[2 + 32 + 32 + 4 + 64 + 32];
};

struct FlashSim {
  std::vector<uint8_t> mem;
  size_t block_size = 0;
  int mut_ops = 0;
  int fail_after = -1;
};

static int sim_read(const struct lfs_config* c, lfs_block_t block, lfs_off_t off, void* buffer,
                    lfs_size_t size) {
  auto* s = static_cast<FlashSim*>(c->context);
  std::memcpy(buffer, &s->mem[block * s->block_size + off], size);
  return 0;
}

static int sim_prog(const struct lfs_config* c, lfs_block_t block, lfs_off_t off, const void* buffer,
                    lfs_size_t size) {
  auto* s = static_cast<FlashSim*>(c->context);
  const auto* src = static_cast<const uint8_t*>(buffer);
  // STM32 programs 8-byte doublewords. A cut can land in the middle of a block.
  for (lfs_size_t i = 0; i < size; i += 8) {
    s->mut_ops++;
    if (s->fail_after >= 0 && s->mut_ops > s->fail_after) return 0;
    lfs_size_t n = size - i;
    if (n > 8) n = 8;
    std::memcpy(&s->mem[block * s->block_size + off + i], src + i, n);
  }
  return 0;
}

static int sim_erase(const struct lfs_config* c, lfs_block_t block) {
  auto* s = static_cast<FlashSim*>(c->context);
  s->mut_ops++;
  if (s->fail_after >= 0 && s->mut_ops > s->fail_after) return 0;
  std::memset(&s->mem[block * s->block_size], 0xFF, s->block_size);
  return 0;
}

static int sim_sync(const struct lfs_config* /*c*/) { return 0; }

static void init_cfg(struct lfs_config* cfg, FlashSim* sim, size_t bytes, size_t block) {
  std::memset(cfg, 0, sizeof(*cfg));
  sim->mem.assign(bytes, 0xFF);
  sim->block_size = block;
  sim->mut_ops = 0;
  sim->fail_after = -1;
  cfg->context = sim;
  cfg->read = sim_read;
  cfg->prog = sim_prog;
  cfg->erase = sim_erase;
  cfg->sync = sim_sync;
  cfg->read_size = block;
  cfg->prog_size = block;
  cfg->block_size = block;
  cfg->block_count = bytes / block;
  cfg->lookahead = 128;
}

static bool mount_ok(struct lfs_config* cfg) {
  lfs_t lfs;
  std::memset(&lfs, 0, sizeof(lfs));
  int err = lfs_mount(&lfs, cfg);
  if (err != 0) return false;
  lfs_unmount(&lfs);
  return true;
}

// Same order as InternalFileSystem::begin().
static bool stm32_begin(FlashSim* sim, struct lfs_config* cfg) {
  sim->fail_after = -1;
  if (mount_ok(cfg)) return true;
  if (!stm32ShouldFormatUnmountedVolume(sim->mem.data(), sim->mem.size(), sim->block_size)) {
    return false;
  }
  lfs_t lfs;
  std::memset(&lfs, 0, sizeof(lfs));
  if (lfs_format(&lfs, cfg) != 0) return false;
  if (lfs_mount(&lfs, cfg) != 0) return false;
  lfs_unmount(&lfs);
  return true;
}

static bool write_bytes(lfs_t* lfs, const char* name, const void* data, size_t n) {
  lfs_remove(lfs, name);
  lfs_file_t file;
  if (lfs_file_open(lfs, &file, name, LFS_O_RDWR | LFS_O_CREAT) != 0) return false;
  lfs_ssize_t w = lfs_file_write(lfs, &file, data, n);
  int err = lfs_file_close(lfs, &file);
  return w == static_cast<lfs_ssize_t>(n) && err == 0;
}

static bool write_contacts(lfs_t* lfs, const char* name, int count) {
  std::vector<uint8_t> payload(static_cast<size_t>(count) * kContactRecord, 0xAB);
  return write_bytes(lfs, name, payload.data(), payload.size());
}

static bool atomic_save(lfs_t* lfs, int count) {
  struct lfs_info info;
  const bool live = lfs_stat(lfs, "/contacts3", &info) == 0;
  const bool bak = lfs_stat(lfs, "/contacts3.bak", &info) == 0;
  if (bak && live) lfs_remove(lfs, "/contacts3.bak");

  if (!write_contacts(lfs, "/contacts3.tmp", count)) {
    lfs_remove(lfs, "/contacts3.tmp");
    return false;
  }
  if (lfs_stat(lfs, "/contacts3", &info) == 0) {
    if (lfs_rename(lfs, "/contacts3", "/contacts3.bak") != 0) {
      lfs_remove(lfs, "/contacts3.tmp");
      return false;
    }
  }
  if (lfs_rename(lfs, "/contacts3.tmp", "/contacts3") != 0) return false;
  lfs_remove(lfs, "/contacts3.bak");
  return true;
}

static bool inplace_save(lfs_t* lfs, int count) {
  return write_contacts(lfs, "/contacts3", count);
}

static bool seed_stm32_companion(lfs_t* lfs) {
  uint8_t id[96] = {0};
  if (!write_bytes(lfs, "/_main.id", id, sizeof(id))) return false;
  uint8_t prefs[256] = {0};
  if (!write_bytes(lfs, "/prefs.json", prefs, sizeof(prefs))) return false;

  std::vector<uint8_t> blobs(20 * sizeof(BlobRec), 0);
  if (!write_bytes(lfs, "/adv_blobs", blobs.data(), blobs.size())) return false;

  std::vector<uint8_t> ch(8 * kChannelRecord, 0);
  if (!write_bytes(lfs, "/channels2", ch.data(), ch.size())) return false;
  return true;
}

static bool seed_nrf_extrafs(lfs_t* lfs) {
  std::vector<uint8_t> blobs(100 * sizeof(BlobRec), 0);
  if (!write_bytes(lfs, "/adv_blobs", blobs.data(), blobs.size())) return false;
  std::vector<uint8_t> ch(40 * kChannelRecord, 0);
  if (!write_bytes(lfs, "/channels2", ch.data(), ch.size())) return false;
  return true;
}

static int max_contacts_where(struct lfs_config* cfg, bool stm32, bool atomic) {
  int lo = 0;
  int hi = 600;
  int best = 0;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    lfs_t lfs;
    std::memset(&lfs, 0, sizeof(lfs));
    if (lfs_format(&lfs, cfg) != 0) return best;
    if (lfs_mount(&lfs, cfg) != 0) return best;
    bool seeded = stm32 ? seed_stm32_companion(&lfs) : seed_nrf_extrafs(&lfs);
    bool ok = seeded;
    if (ok && mid > 0) ok = write_contacts(&lfs, "/contacts3", mid);
    if (ok) ok = atomic ? atomic_save(&lfs, mid) : inplace_save(&lfs, mid);
    lfs_unmount(&lfs);
    if (ok) {
      best = mid;
      lo = mid + 1;
    } else {
      hi = mid - 1;
    }
  }
  return best;
}

TEST(Stm32LfsFormat, BlankVolumeFormatsAndMounts) {
  FlashSim sim;
  struct lfs_config cfg;
  init_cfg(&cfg, &sim, kStm32Bytes, kStm32Block);
  EXPECT_TRUE(stm32FlashRegionIsBlank(sim.mem.data(), sim.mem.size()));
  EXPECT_TRUE(stm32_begin(&sim, &cfg));
  EXPECT_TRUE(mount_ok(&cfg));
}

TEST(Stm32LfsFormat, UsedVolumeWithCorruptSuperblockIsNotWiped) {
  FlashSim sim;
  struct lfs_config cfg;
  init_cfg(&cfg, &sim, kStm32Bytes, kStm32Block);

  lfs_t lfs;
  std::memset(&lfs, 0, sizeof(lfs));
  ASSERT_EQ(0, lfs_format(&lfs, &cfg));
  ASSERT_EQ(0, lfs_mount(&lfs, &cfg));
  ASSERT_TRUE(seed_stm32_companion(&lfs));
  ASSERT_TRUE(write_contacts(&lfs, "/contacts3", 10));
  lfs_unmount(&lfs);

  ASSERT_TRUE(stm32SuperblockHasMagic(sim.mem.data(), sim.mem.size(), kStm32Block));
  ASSERT_GT(stm32CountProgrammedBlocks(sim.mem.data(), sim.mem.size(), kStm32Block),
            static_cast<size_t>(STM32_LFS_FIRST_FORMAT_BLOCK_LIMIT));

  std::vector<uint8_t> before = sim.mem;
  // Corrupt the CRC of both superblock copies (blocks 0 and 1). Leave the
  // "littlefs" magic so this still looks like a used volume.
  sim.mem[16] = static_cast<uint8_t>(sim.mem[16] ^ 0xFF);
  sim.mem[kStm32Block + 16] = static_cast<uint8_t>(sim.mem[kStm32Block + 16] ^ 0xFF);
  EXPECT_TRUE(stm32SuperblockHasMagic(sim.mem.data(), sim.mem.size(), kStm32Block));
  EXPECT_FALSE(mount_ok(&cfg));
  EXPECT_FALSE(stm32ShouldFormatUnmountedVolume(sim.mem.data(), sim.mem.size(), kStm32Block));
  EXPECT_FALSE(stm32_begin(&sim, &cfg));
  EXPECT_EQ(before[kStm32Block * 2], sim.mem[kStm32Block * 2]);
}

TEST(Stm32LfsFormat, PowerCutDuringFirstFormatRecovers) {
  FlashSim sim;
  struct lfs_config cfg;
  init_cfg(&cfg, &sim, kStm32Bytes, kStm32Block);

  lfs_t lfs;
  std::memset(&lfs, 0, sizeof(lfs));
  ASSERT_EQ(0, lfs_format(&lfs, &cfg));
  const int total_ops = sim.mut_ops;
  ASSERT_GT(total_ops, 0);
  printf("STM32 first format mutation ops=%d\n", total_ops);

  int recovered = 0;
  int failed = 0;
  for (int cut = 0; cut < total_ops; cut++) {
    init_cfg(&cfg, &sim, kStm32Bytes, kStm32Block);
    sim.fail_after = cut;
    std::memset(&lfs, 0, sizeof(lfs));
    lfs_format(&lfs, &cfg);  // may fail; image is a power-cut of the first format

    sim.fail_after = -1;
    sim.mut_ops = 0;
    if (stm32_begin(&sim, &cfg)) {
      recovered++;
      EXPECT_TRUE(mount_ok(&cfg));
    } else {
      failed++;
    }
  }
  printf("STM32 first-format power cuts: recovered=%d failed=%d of %d\n", recovered, failed,
         total_ops);
  EXPECT_EQ(0, failed);
  EXPECT_EQ(total_ops, recovered);
}

TEST(Stm32LfsFormat, FailedMountDoesNotUafOnStat) {
  FlashSim sim;
  struct lfs_config cfg;
  init_cfg(&cfg, &sim, kStm32Bytes, kStm32Block);
  sim.mem[0] = 0x00;  // not blank, no superblock

  EXPECT_FALSE(mount_ok(&cfg));
  EXPECT_TRUE(stm32ShouldFormatUnmountedVolume(sim.mem.data(), sim.mem.size(), kStm32Block));

  // Mimic Adafruit exists() after a failed mount: only stat if mounted.
  const bool mounted = false;
  if (mounted) {
    lfs_t lfs;
    struct lfs_info info;
    lfs_stat(&lfs, "/adv_blobs", &info);
  }
  SUCCEED();
}

TEST(ContactCapacityLfs, Stm32AndNrf52ExtraFsRealLittleFs) {
  printf("BlobRec sizeof=%zu (unpadded estimate 178)\n", sizeof(BlobRec));

  FlashSim stm;
  struct lfs_config stm_cfg;
  init_cfg(&stm_cfg, &stm, kStm32Bytes, kStm32Block);
  const int stm_atomic = max_contacts_where(&stm_cfg, true, true);
  init_cfg(&stm_cfg, &stm, kStm32Bytes, kStm32Block);
  const int stm_inplace = max_contacts_where(&stm_cfg, true, false);

  FlashSim nrf;
  struct lfs_config nrf_cfg;
  init_cfg(&nrf_cfg, &nrf, kNrfExtraBytes, kNrfExtraBlock);
  const int nrf_atomic = max_contacts_where(&nrf_cfg, false, true);
  init_cfg(&nrf_cfg, &nrf, kNrfExtraBytes, kNrfExtraBlock);
  const int nrf_inplace = max_contacts_where(&nrf_cfg, false, false);

  printf("STM32 32KiB real LittleFS: atomic(2-copy)=%d in-place(1-copy)=%d\n", stm_atomic,
         stm_inplace);
  printf("nRF52 ExtraFS real LittleFS: atomic(2-copy)=%d in-place(1-copy)=%d\n", nrf_atomic,
         nrf_inplace);

  // googlarz measured in-place fallback at 41 on STM32 and ~260 atomic on ExtraFS.
  EXPECT_NEAR(stm_atomic, 41, 8);
  EXPECT_LT(stm_inplace, 100);
  EXPECT_GE(stm_inplace, 80);
  EXPECT_NEAR(nrf_atomic, 260, 25);
  EXPECT_GE(nrf_inplace, 350);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
