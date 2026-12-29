#pragma once

#include <stddef.h>
#include <stdint.h>

// STM32 flash erased cells read as 0xFF. A LittleFS region that has never
// been formatted is still in that erased state.
inline bool stm32FlashRegionIsBlank(const uint8_t* data, size_t len) {
  if (data == nullptr) return false;
  for (size_t i = 0; i < len; i++) {
    if (data[i] != 0xFF) return false;
  }
  return true;
}

// lfs_format() on a blank volume allocates the superblock pair and the root
// pair (blocks 0-3). It programs a subset of those and never writes further
// blocks. Identity, prefs, and contacts allocate block 4 and up.
#ifndef STM32_LFS_FIRST_FORMAT_BLOCKS
#define STM32_LFS_FIRST_FORMAT_BLOCKS 4
#endif

// After a failed mount, format only a blank chip or a first format that was
// interrupted (programming confined to blocks 0-3). Data past that footprint
// is treated as a used volume and is left alone, even if the superblock
// magic is gone. FORMAT_FS is an explicit wipe in InternalFileSystem::begin().
inline bool stm32ShouldFormatAfterFailedMount(const uint8_t* data, size_t len,
                                              size_t block_size) {
  if (data == nullptr || block_size == 0) return false;
  const size_t skip = block_size * (size_t)STM32_LFS_FIRST_FORMAT_BLOCKS;
  if (len <= skip) return stm32FlashRegionIsBlank(data, len);
  return stm32FlashRegionIsBlank(data + skip, len - skip);
}
