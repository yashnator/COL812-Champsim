#include <catch.hpp>

#include "cache.h"
#include "cache_builder.h"
#include "mocks.hpp"
#include "llc_router.h"

#include "../prefetcher/no/no.h"
#include "../replacement/lru/lru.h"

constexpr champsim::data::bits OFFSET_BITS{6};

// Four addresses whose slice assignments are known in advance (2 slices):
//   block 0 (0x000): hash = (0^0^0)%2 = 0  -> slice 0
//   block 1 (0x040): hash = (1^0^0)%2 = 1  -> slice 1
//   block 2 (0x080): hash = (2^0^0)%2 = 0  -> slice 0
//   block 3 (0x0C0): hash = (3^0^0)%2 = 1  -> slice 1
const std::array<champsim::address, 4> ADDRS{
    champsim::address{0x000ULL},
    champsim::address{0x040ULL},
    champsim::address{0x080ULL},
    champsim::address{0x0C0ULL},
};

using llc_builder = champsim::cache_builder<
    champsim::cache_builder_module_type_holder<no>,
    champsim::cache_builder_module_type_holder<lru>>;

SCENARIO("4 LOAD requests traverse a 2-slice LLC — each slice sees 2 real misses and all responses return")
{
  GIVEN("A 2-slice LLC wired through the LLCRouter, each slice backed by a mock DRAM")
  {
    constexpr auto HIT_LAT  = 4;
    constexpr auto FILL_LAT = 2;
    constexpr auto DRAM_LAT = 4;

    // Per-slice mock DRAM: auto-returns every request after DRAM_LAT cycles
    do_nothing_MRC mock_dram_0{DRAM_LAT};
    do_nothing_MRC mock_dram_1{DRAM_LAT};

    // Channels: router writes here, each LLC slice reads from its own
    champsim::channel slice_ch_0{};
    champsim::channel slice_ch_1{};

    // Router's input channel: requests go in here, responses come out here
    champsim::channel router_input{};

    // LLC slice 0: reads from slice_ch_0, writes misses to mock_dram_0
    CACHE llc_0{llc_builder{}
                    .name("LLC_Slice_0")
                    .upper_levels({&slice_ch_0})
                    .lower_level(&mock_dram_0.queues)
                    .hit_latency(HIT_LAT)
                    .fill_latency(FILL_LAT)
                    .offset_bits(OFFSET_BITS)
                    .sets_factor(4)
                    .ways(4)
                    .reset_prefetch_as_load()
                    .reset_virtual_prefetch()
                    .reset_wq_checks_full_addr()
                    .prefetch_activate(access_type::LOAD, access_type::PREFETCH)};

    // LLC slice 1: reads from slice_ch_1, writes misses to mock_dram_1
    CACHE llc_1{llc_builder{}
                    .name("LLC_Slice_1")
                    .upper_levels({&slice_ch_1})
                    .lower_level(&mock_dram_1.queues)
                    .hit_latency(HIT_LAT)
                    .fill_latency(FILL_LAT)
                    .offset_bits(OFFSET_BITS)
                    .sets_factor(4)
                    .ways(4)
                    .reset_prefetch_as_load()
                    .reset_virtual_prefetch()
                    .reset_wq_checks_full_addr()
                    .prefetch_activate(access_type::LOAD, access_type::PREFETCH)};

    // Router sits between router_input and the two LLC slices
    LLCRouter router{&router_input, {&slice_ch_0, &slice_ch_1}, OFFSET_BITS};

    std::array<champsim::operable*, 5> sim{{&llc_0, &llc_1, &router, &mock_dram_0, &mock_dram_1}};
    for (auto* e : sim) {
      e->initialize();
      e->warmup = false;
      e->begin_phase();
    }

    WHEN("4 LOAD requests are issued — 2 destined for each slice")
    {
      for (std::size_t i = 0; i < ADDRS.size(); ++i) {
        champsim::channel::request_type req{};
        req.address  = ADDRS[i];
        req.v_address = ADDRS[i];
        req.instr_id = static_cast<uint64_t>(i);
        req.cpu      = 0;
        req.type     = access_type::LOAD;
        router_input.add_rq(req);
      }

      // Run long enough for all misses to fill from DRAM and return
      for (int cycle = 0; cycle < 200; ++cycle)
        for (auto* e : sim)
          e->_operate();

      THEN("The router sent exactly 2 requests to each slice")
      {
        CHECK(router.slice_request_count[0] == 2);
        CHECK(router.slice_request_count[1] == 2);
      }

      THEN("Each LLC slice recorded exactly 2 misses — real cache lookups happened")
      {
        CHECK(llc_0.sim_stats.misses.value_or(std::pair{access_type::LOAD, 0u}, 0) == 2);
        CHECK(llc_1.sim_stats.misses.value_or(std::pair{access_type::LOAD, 0u}, 0) == 2);
      }

      THEN("All 4 responses arrived back at the router input channel — the full round trip completed")
      {
        CHECK(router_input.returned.size() == 4);
      }
    }
  }
}
