# SPDX-License-Identifier: GPL-3.0-or-later
# Native autopilot: reads the World, issues the same commands a client
# would. No SDL, no screen scrape. docs/autopilot.md.
add_library(autopilot STATIC
    assist.cpp
    binding.cpp
    brain.cpp
    builds.cpp
    charms.cpp
    countess_trip.cpp
    crafting.cpp
    decision.cpp
    errands.cpp
    evaluation.cpp
    farm.cpp
    farm_stats.cpp
    fighter.cpp
    gear.cpp
    gear_advisor.cpp
    independent_party.cpp
    items.cpp
    journey.cpp
    loot_filter.cpp
    member_orders.cpp
    mercenaries.cpp
    npcs.cpp
    party_gear.cpp
    route.cpp
    runewords.cpp
    sharing.cpp
    snapshot.cpp
    sockets.cpp
    surplus.cpp
    town.cpp
    walker.cpp
    wayside.cpp
)
target_include_directories(autopilot PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(autopilot PUBLIC game)
target_compile_features(autopilot PUBLIC cxx_std_${CMAKE_CXX_STANDARD})
d2d_check_headers(autopilot_headers LINK autopilot)
