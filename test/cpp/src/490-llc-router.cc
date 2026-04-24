#include <catch.hpp>

#include "channel.h"
#include "llc_router.h"

// 64-byte cache lines
constexpr champsim::data::bits OFFSET_BITS{6};

// block 0 (addr 0x000): hash = 0 % 2 = 0  -> slice 0
// block 1 (addr 0x040): hash = 1 % 2 = 1  -> slice 1
const champsim::address ADDR_SLICE_0{0x000ULL};
const champsim::address ADDR_SLICE_1{0x040ULL};

SCENARIO("Slicing is happening: two addresses are routed to two different slices and responses return to L2")
{
  GIVEN("A router with 2 slices and two requests for different slices")
  {
    champsim::channel input_ch{};
    champsim::channel slice_ch_0{};
    champsim::channel slice_ch_1{};
    LLCRouter router{&input_ch, {&slice_ch_0, &slice_ch_1}, OFFSET_BITS};

    // Confirm the hash sends these addresses to different slices
    REQUIRE(llc_slice_hash(ADDR_SLICE_0, OFFSET_BITS, 2) == 0);
    REQUIRE(llc_slice_hash(ADDR_SLICE_1, OFFSET_BITS, 2) == 1);

    champsim::channel::request_type req0{};
    req0.address = ADDR_SLICE_0;
    req0.response_requested = true;

    champsim::channel::request_type req1{};
    req1.address = ADDR_SLICE_1;
    req1.response_requested = true;

    input_ch.add_rq(req0);
    input_ch.add_rq(req1);

    WHEN("The router ticks once")
    {
      router._operate();

      THEN("Each request landed in its own slice and not the other")
      {
        // slice 0 got exactly req0
        REQUIRE(slice_ch_0.RQ.size() == 1);
        REQUIRE(slice_ch_0.RQ.front().address == ADDR_SLICE_0);

        // slice 1 got exactly req1
        REQUIRE(slice_ch_1.RQ.size() == 1);
        REQUIRE(slice_ch_1.RQ.front().address == ADDR_SLICE_1);

        // no cross-contamination
        REQUIRE(slice_ch_0.WQ.empty());
        REQUIRE(slice_ch_1.WQ.empty());
      }

      THEN("The input RQ is drained")
      {
        REQUIRE(input_ch.RQ.empty());
      }

      AND_WHEN("Each slice returns its response")
      {
        slice_ch_0.returned.push_back(champsim::channel::response_type{req0});
        slice_ch_1.returned.push_back(champsim::channel::response_type{req1});
        router._operate();

        THEN("Both responses arrive back at L2 in the input channel's returned queue")
        {
          REQUIRE(input_ch.returned.size() == 2);
        }

        THEN("The slice returned queues are cleared")
        {
          REQUIRE(slice_ch_0.returned.empty());
          REQUIRE(slice_ch_1.returned.empty());
        }
      }
    }
  }
}
