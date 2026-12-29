#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// STM32 flash erased cells read as 0xFF. A LittleFS region that has never
// been formatted is still in that erased state.
inline bool stm32FlashRegionIsBlank(const uint8_t* data, size_t len) {
  if (data == nullptr) return false;
  for (size_t i = 0; i < len; i++) {
    if (data[i] != 0xFF) return false;
  }
  return true;
}

// LittleFS v1 writes the magic into the superblock pair (blocks 0 and 1).
// Search those two blocks so a partial program still counts.
inline bool stm32SuperblockHasMagic(const uint8_t* data, size_t len, size_t block_size) {
  if (data == nullptr || block_size == 0) return false;
  size_t search_len = block_size * 2;
  if (search_len > len) search_len = len;
  if (search_len < 8) return false;
  static const char kMagic[] = "littlefs";
  for (size_t i = 0; i + 8 <= search_len; i++) {
    if (memcmp(data + i, kMagic, 8) == 0) return true;
  }
  return false;
}

inline size_t stm32CountProgrammedBlocks(const uint8_t* data, size_t len, size_t block_size) {
  if (data == nullptr || block_size == 0) return 0;
  size_t n = 0;
  size_t blocks = len / block_size;
  for (size_t b = 0; b < blocks; b++) {
    if (!stm32FlashRegionIsBlank(data + b * block_size, block_size)) n++;
  }
  return n;
}

// First lfs_format() allocates two directory pairs (superblock + root) = 4
// blocks. User files (identity, prefs, blobs, contacts) need more than that.
#ifndef STM32_LFS_FIRST_FORMAT_BLOCK_LIMIT
#define STM32_LFS_FIRST_FORMAT_BLOCK_LIMIT 4
#endif

// After a failed mount, format a volume that never became a real filesystem:
// blank flash, an interrupted first format (no superblock magic), or a
// format that died after writing magic but before any user files. A volume
// with magic and more programmed blocks than a first format is left alone.
inline bool stm32ShouldFormatUnmountedVolume(const uint8_t* data, size_t len, size_t block_size) {
  if (data == nullptr || block_size == 0) return false;
  if (stm32FlashRegionIsBlank(data, len)) return true;
  if (!stm32SuperblockHasMagic(data, len, block_size)) return true;
  return stm32CountProgrammedBlocks(data, len, block_size) <= STM32_LFS_FIRST_FORMAT_BLOCK_LIMIT;
}
