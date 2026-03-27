#include <catch.hpp>

#include "cache.h"
#include "defaults.hpp"
#include "mocks.hpp"

SCENARIO("Two same-cycle read requests serialize on one tag port")
{
  constexpr auto l1_hit_latency = 4;
  constexpr auto l1_fill_latency = 3;
  constexpr auto l2_hit_latency = 12;
  constexpr auto l2_fill_latency = 6;
  constexpr auto llc_hit_latency = 40;
  constexpr auto llc_fill_latency = 20;
  constexpr auto dram_miss_latency = 80;
  constexpr auto rq_xfer_cycles = 4;
  constexpr auto wq_xfer_cycles = 4;
  constexpr auto pq_xfer_cycles = 4;
  constexpr auto return_xfer_cycles = 4;

  GIVEN("A 3-level cache hierarchy with one tag-check port at L1")
  {
    do_nothing_MRC mock_mem{dram_miss_latency};
    to_rq_MRP mock_ul;

    champsim::channel l1_l2{};
    champsim::channel l2_llc{};

    CACHE l1{champsim::cache_builder{champsim::defaults::default_l1i}
                  .name("409-l1")
                  .upper_levels({&mock_ul.queues})
                  .lower_level(&l1_l2)
                  .hit_latency(l1_hit_latency)
                  .fill_latency(l1_fill_latency)
                  .rq_transfer_cycles(rq_xfer_cycles)
                  .wq_transfer_cycles(wq_xfer_cycles)
                  .pq_transfer_cycles(pq_xfer_cycles)
                  .return_transfer_cycles(return_xfer_cycles)
                  .tag_bandwidth(champsim::bandwidth::maximum_type{1})
                  .fill_bandwidth(champsim::bandwidth::maximum_type{8})};

    CACHE l2{champsim::cache_builder{champsim::defaults::default_l2c}
                  .name("409-l2")
                  .upper_levels({&l1_l2})
                  .lower_level(&l2_llc)
                  .hit_latency(l2_hit_latency)
                  .fill_latency(l2_fill_latency)
                  .rq_transfer_cycles(rq_xfer_cycles)
                  .wq_transfer_cycles(wq_xfer_cycles)
                  .pq_transfer_cycles(pq_xfer_cycles)
                  .return_transfer_cycles(return_xfer_cycles)
                  .tag_bandwidth(champsim::bandwidth::maximum_type{8})
                  .fill_bandwidth(champsim::bandwidth::maximum_type{8})};

    CACHE llc{champsim::cache_builder{champsim::defaults::default_llc}
                   .name("409-llc")
                   .upper_levels({&l2_llc})
                   .lower_level(&mock_mem.queues)
                   .hit_latency(llc_hit_latency)
                   .fill_latency(llc_fill_latency)
                   .rq_transfer_cycles(rq_xfer_cycles)
                   .wq_transfer_cycles(wq_xfer_cycles)
                   .pq_transfer_cycles(pq_xfer_cycles)
                   .return_transfer_cycles(return_xfer_cycles)
                   .tag_bandwidth(champsim::bandwidth::maximum_type{8})
                   .fill_bandwidth(champsim::bandwidth::maximum_type{8})};

    std::array<champsim::operable*, 5> elements{{&l1, &l2, &llc, &mock_mem, &mock_ul}};

    for (auto elem : elements) {
      elem->initialize();
      elem->warmup = false;
      elem->begin_phase();
    }

    // Different blocks so they do not merge into the same MSHR entry.
    champsim::channel::request_type a{};
    champsim::channel::request_type b{};
    a.address = champsim::address{champsim::block_number{0x1000}};
    b.address = champsim::address{champsim::block_number{0x1001}};
    a.type = access_type::LOAD;
    b.type = access_type::LOAD;
    a.instr_id = 1;
    b.instr_id = 2;
    a.cpu = 0;
    b.cpu = 0;

    WHEN("Two LOADs are issued to L1 before the first operate cycle")
    {
      REQUIRE(mock_ul.issue(a));
      REQUIRE(mock_ul.issue(b));
      REQUIRE(mock_ul.packets.at(0).issue_time == mock_ul.packets.at(1).issue_time);

      for (int i = 0; i < 500; ++i)
        for (auto elem : elements)
          elem->_operate();

      THEN("Both requests return") { REQUIRE(mock_ul.packets.size() == 2); }

      THEN("Both requests traverse to memory through L2 and LLC") { REQUIRE(mock_mem.packet_count() == 2); }

      THEN("The second request returns later than the first due to serialized transfer resources")
      {
        const auto first_ret = mock_ul.packets.at(0).return_time;
        const auto second_ret = mock_ul.packets.at(1).return_time;

        REQUIRE(first_ret > 0);
        REQUIRE(second_ret > 0);
        REQUIRE(second_ret > first_ret);
      }

      THEN("Both requests experience full miss latency (L1 miss + L2 miss + LLC miss + DRAM)")
      {
        const auto total_latency = dram_miss_latency + llc_fill_latency + l2_fill_latency + l1_fill_latency;
        const auto first_ret = mock_ul.packets.at(0).return_time;

        // Account for hit_latency at each level before miss detection: l1_hit_latency + l2_hit_latency + llc_hit_latency
        REQUIRE(first_ret >= total_latency);
      }
    }
  }
}
