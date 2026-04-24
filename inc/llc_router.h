#pragma once

#include <cstdint>
#include <vector>

#include "channel.h"
#include "chrono.h"
#include "operable.h"

// XOR-based hash mapping a cache block address to a slice index.
// offset_bits is the number of block-offset bits (typically LOG2_BLOCK_SIZE).
uint32_t llc_slice_hash(champsim::address addr, champsim::data::bits offset_bits, uint32_t num_slices);

class LLCRouter : public champsim::operable
{
  champsim::channel* input;
  std::vector<champsim::channel*> slices;
  champsim::data::bits offset_bits;

  uint32_t slice_id(champsim::address addr) const;

public:
  std::vector<uint64_t> slice_request_count;

  LLCRouter(champsim::channel* input_, std::vector<champsim::channel*> slices_, champsim::data::bits offset_bits_,
            champsim::chrono::picoseconds clock_period_ = champsim::chrono::picoseconds{250});

  long operate() override;
  void print_deadlock() override;
};
