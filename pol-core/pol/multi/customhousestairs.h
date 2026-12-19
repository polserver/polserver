#pragma once

#include <algorithm>
#include <array>

#include "clib/rawtypes.h"

namespace Pol::Multi
{
// The way a stair climbs
enum class StairDir
{
  North,
  West,
  South,
  East
};

// One style of the client's stairs.txt. The arrays are in the order of StairDir, 0 means that the
// style has no such stair.
struct StairStyle
{
  u16 block;
  std::array<u16, 4> stairs;
  std::array<u16, 4> multis;  // multi ids of the whole staircases
};

inline constexpr std::array<StairStyle, 19> STAIR_STYLES{ {
    { .block = 0x738,  // Dark Wood
      .stairs = { 0x739, 0x73A, 0x73B, 0x73C },
      .multis = { 0x1DB0, 0x1DB3, 0x1DB2, 0x1DB1 } },
    { .block = 0x7A3,  // Grey Stone
      .stairs = { 0x7A4, 0x7A5, 0x7A6, 0x7A7 },
      .multis = { 0x1DB4, 0x1DB7, 0x1DB6, 0x1DB5 } },
    { .block = 0x788,  // Weathered Stone
      .stairs = { 0x789, 0x78A, 0x78B, 0x78C },
      .multis = { 0x1DB8, 0x1DBB, 0x1DBA, 0x1DB9 } },
    { .block = 0x721,  // Light Wood
      .stairs = { 0x722, 0x723, 0x724, 0x725 },
      .multis = { 0x1DBC, 0x1DBF, 0x1DBE, 0x1DBD } },
    { .block = 0x71E,  // Granite
      .stairs = { 0x71F, 0x736, 0x737, 0x749 },
      .multis = { 0x1DC0, 0x1DC3, 0x1DC2, 0x1DC1 } },
    { .block = 0x709,  // Tan Marble
      .stairs = { 0x70A, 0x70B, 0x70C, 0x70D },
      .multis = { 0x1DC4, 0x1DC7, 0x1DC6, 0x1DC5 } },
    { .block = 0x3EE,  // Sandstone
      .stairs = { 0x3EF, 0x3F0, 0x3F1, 0x3F2 },
      .multis = { 0x1DC8, 0x1DCB, 0x1DCA, 0x1DC9 } },
    { .block = 0x76C,  // Sandstone Brick
      .stairs = { 0x76D, 0x76E, 0x76F, 0x770 },
      .multis = { 0x1DCC, 0x1DCF, 0x1DCE, 0x1DCD } },
    { .block = 0x750,  // Light Stone
      .stairs = { 0x751, 0x752, 0x753, 0x754 },
      .multis = { 0x1DD0, 0x1DD3, 0x1DD2, 0x1DD1 } },
    { .block = 0x7BA,  // Red
      .stairs = { 0x7BB, 0x7BC, 0, 0 },
      .multis = { 0x1DD4, 0x1DD7, 0, 0 } },
    { .block = 0x35D2,  // Crystal
      .stairs = { 0x35D4, 0x35D3, 0x35D6, 0x35D5 },
      .multis = { 0x1DD8, 0x1DDB, 0x1DDA, 0x1DD9 } },
    { .block = 0x3609,  // Shadow
      .stairs = { 0x360B, 0x360A, 0x360D, 0x360C },
      .multis = { 0x1DDC, 0x1DDF, 0x1DDE, 0x1DDD } },
    { .block = 0x4317,  // Gargish 1
      .stairs = { 0x4360, 0x435E, 0x435F, 0x4361 },
      .multis = { 0x1DE0, 0x1DE3, 0x1DE2, 0x1DE1 } },
    { .block = 0x4317,  // Gargish 2
      .stairs = { 0x435C, 0x4362, 0x435B, 0x4365 },
      .multis = { 0x1DE4, 0x1DE7, 0x1DE6, 0x1DE5 } },
    { .block = 0x4318,  // Gargish 3
      .stairs = { 0x4364, 0x435A, 0x4363, 0x435D },
      .multis = { 0x1DE8, 0x1DEB, 0x1DEA, 0x1DE9 } },
    { .block = 0x4B07,  // Gothic
      .stairs = { 0x4B05, 0x4B04, 0x4B34, 0x4B33 },
      .multis = { 0x1DEC, 0x1DEF, 0x1DEE, 0x1DED } },
    { .block = 0x7807,  // Board and Batten
      .stairs = { 0x7809, 0x7808, 0x780A, 0x780B },
      .multis = { 0x1DF0, 0x1DF3, 0x1DF2, 0x1DF1 } },
    { .block = 0x9AEA,  // Jungle
      .stairs = { 0x9AEB, 0x9AEC, 0x9AED, 0x9AEE },
      .multis = { 0x1DF4, 0x1DF7, 0x1DF6, 0x1DF5 } },
    { .block = 0x9B4F,  // Shadowguard
      .stairs = { 0x9B50, 0x9B51, 0x9B52, 0x9B53 },
      .multis = { 0x1DF8, 0x1DFB, 0x1DFA, 0x1DF9 } },
} };

// Whether the multi is a staircase the house editor offers
constexpr bool is_stair_multi( u16 multiid )
{
  return multiid != 0 &&
         std::ranges::any_of(
             STAIR_STYLES, [=]( const StairStyle& style )
             { return std::ranges::find( style.multis, multiid ) != style.multis.end(); } );
}
}  // namespace Pol::Multi
