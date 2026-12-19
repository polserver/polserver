#pragma once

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

// One style of the client's stairs.txt. The stairs are in the order of StairDir, 0 means that the
// style has no such stair.
struct StairStyle
{
  u16 block;
  std::array<u16, 4> stairs;
};

inline constexpr std::array<StairStyle, 19> STAIR_STYLES{ {
    { .block = 0x738,  // Dark Wood
      .stairs = { 0x739, 0x73A, 0x73B, 0x73C } },
    { .block = 0x7A3,  // Grey Stone
      .stairs = { 0x7A4, 0x7A5, 0x7A6, 0x7A7 } },
    { .block = 0x788,  // Weathered Stone
      .stairs = { 0x789, 0x78A, 0x78B, 0x78C } },
    { .block = 0x721,  // Light Wood
      .stairs = { 0x722, 0x723, 0x724, 0x725 } },
    { .block = 0x71E,  // Granite
      .stairs = { 0x71F, 0x736, 0x737, 0x749 } },
    { .block = 0x709,  // Tan Marble
      .stairs = { 0x70A, 0x70B, 0x70C, 0x70D } },
    { .block = 0x3EE,  // Sandstone
      .stairs = { 0x3EF, 0x3F0, 0x3F1, 0x3F2 } },
    { .block = 0x76C,  // Sandstone Brick
      .stairs = { 0x76D, 0x76E, 0x76F, 0x770 } },
    { .block = 0x750,  // Light Stone
      .stairs = { 0x751, 0x752, 0x753, 0x754 } },
    { .block = 0x7BA,  // Red
      .stairs = { 0x7BB, 0x7BC, 0, 0 } },
    { .block = 0x35D2,  // Crystal
      .stairs = { 0x35D4, 0x35D3, 0x35D6, 0x35D5 } },
    { .block = 0x3609,  // Shadow
      .stairs = { 0x360B, 0x360A, 0x360D, 0x360C } },
    { .block = 0x4317,  // Gargish 1
      .stairs = { 0x4360, 0x435E, 0x435F, 0x4361 } },
    { .block = 0x4317,  // Gargish 2
      .stairs = { 0x435C, 0x4362, 0x435B, 0x4365 } },
    { .block = 0x4318,  // Gargish 3
      .stairs = { 0x4364, 0x435A, 0x4363, 0x435D } },
    { .block = 0x4B07,  // Gothic
      .stairs = { 0x4B05, 0x4B04, 0x4B34, 0x4B33 } },
    { .block = 0x7807,  // Board and Batten
      .stairs = { 0x7809, 0x7808, 0x780A, 0x780B } },
    { .block = 0x9AEA,  // Jungle
      .stairs = { 0x9AEB, 0x9AEC, 0x9AED, 0x9AEE } },
    { .block = 0x9B4F,  // Shadowguard
      .stairs = { 0x9B50, 0x9B51, 0x9B52, 0x9B53 } },
} };
}  // namespace Pol::Multi
