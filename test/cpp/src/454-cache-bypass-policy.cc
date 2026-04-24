#include <catch.hpp>

#include "cache.h"
#include "defaults.hpp"
#include "mocks.hpp"

// Helper: build a standard single-level cache with the given bypass_probability.
// Returns the cache, mock lower level, and mock upper level as a tuple.
// Caller must operate them for enough cycles.

SCENARIO("bypass_probability=0.0 never bypasses cache fills")
{
  GIVEN("A cache with bypass disabled")
  {
    constexpr uint64_t hit_latency = 2;
    constexpr uint64_t fill_latency = 2;
    do_nothing_MRC mock_ll;
    to_rq_MRP mock_ul;
    CACHE uut{champsim::cache_builder{champsim::defaults::default_l1d}
                  .name("454-no-bypass")
                  .sets(1)
                  .ways(4)
                  .upper_levels({&mock_ul.queues})
                  .lower_level(&mock_ll.queues)
                  .hit_latency(hit_latency)
                  .fill_latency(fill_latency)
                  .offset_bits(champsim::data::bits{})};
    uut.bypass_probability = 0.0;

    std::array<champsim::operable*, 3> elements{{&mock_ll, &uut, &mock_ul}};
    for (auto elem : elements) {
      elem->initialize();
      elem->warmup = false;
      elem->begin_phase();
    }

    WHEN("Several LOAD misses occur")
    {
      for (uint64_t addr = 0x1000; addr < 0x4000; addr += 0x1000) {
        decltype(mock_ul)::request_type pkt;
        pkt.address = champsim::address{addr};
        pkt.cpu = 0;
        pkt.type = access_type::LOAD;
        pkt.instr_id = addr;
        mock_ul.issue(pkt);
      }

      for (int i = 0; i < 100; ++i)
        for (auto elem : elements)
          elem->_operate();

      THEN("No bypasses are recorded")
      {
        REQUIRE(uut.sim_stats.bypass_at_miss == 0);
        REQUIRE(uut.sim_stats.bypass_at_fill == 0);
      }

      THEN("The lower level received the requests") { REQUIRE(mock_ll.packet_count() == 3); }
    }
  }
}

SCENARIO("bypass_probability=1.0 bypasses every LOAD miss fill")
{
  GIVEN("A cache with full bypass enabled")
  {
    constexpr uint64_t hit_latency = 2;
    constexpr uint64_t fill_latency = 2;
    do_nothing_MRC mock_ll;
    to_rq_MRP mock_ul;
    CACHE uut{champsim::cache_builder{champsim::defaults::default_l1d}
                  .name("454-full-bypass")
                  .sets(1)
                  .ways(4)
                  .upper_levels({&mock_ul.queues})
                  .lower_level(&mock_ll.queues)
                  .hit_latency(hit_latency)
                  .fill_latency(fill_latency)
                  .offset_bits(champsim::data::bits{})};
    uut.bypass_probability = 1.0;

    std::array<champsim::operable*, 3> elements{{&mock_ll, &uut, &mock_ul}};
    for (auto elem : elements) {
      elem->initialize();
      elem->warmup = false;
      elem->begin_phase();
    }

    WHEN("Three LOAD misses occur at distinct addresses")
    {
      for (uint64_t i = 0; i < 3; ++i) {
        decltype(mock_ul)::request_type pkt;
        pkt.address = champsim::address{(i + 1) * 0x1000};
        pkt.cpu = 0;
        pkt.type = access_type::LOAD;
        pkt.instr_id = i;
        mock_ul.issue(pkt);
      }

      for (int i = 0; i < 200; ++i)
        for (auto elem : elements)
          elem->_operate();

      THEN("All three misses are counted as bypassed")
      {
        REQUIRE(uut.sim_stats.bypass_at_miss == 3);
      }

      THEN("The lower level still received all three requests (data still fetched)")
      {
        REQUIRE(mock_ll.packet_count() == 3);
      }

      THEN("A subsequent access to the same address still misses (nothing was cached)")
      {
        // Reset miss counter baseline
        const auto prev_misses = uut.sim_stats.misses.total();

        decltype(mock_ul)::request_type pkt;
        pkt.address = champsim::address{0x1000};
        pkt.cpu = 0;
        pkt.type = access_type::LOAD;
        pkt.instr_id = 99;
        mock_ul.issue(pkt);

        for (int i = 0; i < 100; ++i)
          for (auto elem : elements)
            elem->_operate();

        REQUIRE(uut.sim_stats.misses.total() > prev_misses);
      }
    }
  }
}

SCENARIO("Writes are never bypassed regardless of bypass_probability")
{
  GIVEN("A cache with full bypass enabled")
  {
    constexpr uint64_t hit_latency = 2;
    constexpr uint64_t fill_latency = 2;
    do_nothing_MRC mock_ll;
    to_wq_MRP mock_ul;
    CACHE uut{champsim::cache_builder{champsim::defaults::default_l1d}
                  .name("454-write-no-bypass")
                  .sets(1)
                  .ways(4)
                  .upper_levels({&mock_ul.queues})
                  .lower_level(&mock_ll.queues)
                  .hit_latency(hit_latency)
                  .fill_latency(fill_latency)
                  .offset_bits(champsim::data::bits{})
                  .set_wq_checks_full_addr()};
    uut.bypass_probability = 1.0;

    std::array<champsim::operable*, 3> elements{{&mock_ll, &uut, &mock_ul}};
    for (auto elem : elements) {
      elem->initialize();
      elem->warmup = false;
      elem->begin_phase();
    }

    WHEN("A WRITE is issued")
    {
      decltype(mock_ul)::request_type pkt;
      pkt.address = champsim::address{0xdeadbeef};
      pkt.cpu = 0;
      pkt.type = access_type::WRITE;
      pkt.instr_id = 1;
      mock_ul.issue(pkt);

      for (int i = 0; i < 100; ++i)
        for (auto elem : elements)
          elem->_operate();

      THEN("No bypasses are recorded for writes")
      {
        REQUIRE(uut.sim_stats.bypass_at_miss == 0);
        REQUIRE(uut.sim_stats.bypass_at_fill == 0);
      }
    }
  }
}

SCENARIO("Bypassed misses still return data to the requester")
{
  GIVEN("A cache with full bypass enabled")
  {
    constexpr uint64_t hit_latency = 2;
    constexpr uint64_t fill_latency = 2;
    do_nothing_MRC mock_ll;
    to_rq_MRP mock_ul;
    CACHE uut{champsim::cache_builder{champsim::defaults::default_l1d}
                  .name("454-bypass-returns-data")
                  .sets(1)
                  .ways(4)
                  .upper_levels({&mock_ul.queues})
                  .lower_level(&mock_ll.queues)
                  .hit_latency(hit_latency)
                  .fill_latency(fill_latency)
                  .offset_bits(champsim::data::bits{})};
    uut.bypass_probability = 1.0;

    std::array<champsim::operable*, 3> elements{{&mock_ll, &uut, &mock_ul}};
    for (auto elem : elements) {
      elem->initialize();
      elem->warmup = false;
      elem->begin_phase();
    }

    WHEN("A LOAD is issued and the bypass fires")
    {
      decltype(mock_ul)::request_type pkt;
      pkt.address = champsim::address{0xbeef0000};
      pkt.cpu = 0;
      pkt.type = access_type::LOAD;
      pkt.instr_id = 1;
      mock_ul.issue(pkt);

      for (int i = 0; i < 200; ++i)
        for (auto elem : elements)
          elem->_operate();

      THEN("The bypass was recorded") { REQUIRE(uut.sim_stats.bypass_at_miss >= 1); }

      THEN("The response was returned to the upper level")
      {
        // mock_ul.packets tracks returned packets; return_time is set when
        // the response arrives back at the upper level.
        REQUIRE_FALSE(mock_ul.packets.empty());
        REQUIRE(mock_ul.packets.front().return_time > 0);
      }
    }
  }
}
