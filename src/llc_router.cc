#include "llc_router.h"

#include <fmt/core.h>

uint32_t llc_slice_hash(champsim::address addr, champsim::data::bits offset_bits, uint32_t num_slices)
{
  uint64_t bits = addr.slice_upper(offset_bits).to<uint64_t>();
  return static_cast<uint32_t>(bits % num_slices);
}

LLCRouter::LLCRouter(champsim::channel* input_, std::vector<champsim::channel*> slices_, champsim::data::bits offset_bits_,
                     champsim::chrono::picoseconds clock_period_)
    : champsim::operable(clock_period_), input(input_), slices(slices_), offset_bits(offset_bits_), slice_request_count(slices_.size(), 0)
{
}

uint32_t LLCRouter::slice_id(champsim::address addr) const { return llc_slice_hash(addr, offset_bits, static_cast<uint32_t>(slices.size())); }

long LLCRouter::operate()
{
  long progress = 0;

  // Aggregate responses from all slices back to L2
  for (auto* slice_ch : slices) {
    for (auto& pkt : slice_ch->returned) {
      input->returned.push_back(pkt);
      ++progress;
    }
    slice_ch->returned.clear();
  }

  // Route requests from L2 to the correct slice
  for (auto& pkt : input->RQ) {
    auto id = slice_id(pkt.address);
    if (slices[id]->add_rq(pkt)) {
      ++slice_request_count[id];
      ++progress;
    }
  }
  input->RQ.clear();

  for (auto& pkt : input->WQ) {
    auto id = slice_id(pkt.address);
    if (slices[id]->add_wq(pkt)) {
      ++slice_request_count[id];
      ++progress;
    }
  }
  input->WQ.clear();

  for (auto& pkt : input->PQ) {
    auto id = slice_id(pkt.address);
    if (slices[id]->add_pq(pkt)) {
      ++slice_request_count[id];
      ++progress;
    }
  }
  input->PQ.clear();

  return progress;
}

void LLCRouter::print_deadlock()
{
  fmt::print("[ROUTER] input RQ: {} WQ: {} PQ: {}\n", input->RQ.size(), input->WQ.size(), input->PQ.size());
  for (std::size_t i = 0; i < slices.size(); i++) {
    fmt::print("[ROUTER] slice {} returned: {}\n", i, slices[i]->returned.size());
  }
}
