// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates RGBPixelGridDefinition's layout math, the mapping between a
// physical grid cell and its position in the DMX stream:
//   - every origin, with and without zig-zag, covers each cell exactly once
//     and round-trips through getPixelGridPosition
//   - upper left with no zig-zag stays row * columns + col, the mapping that
//     was hardcoded before the layout properties existed
//   - zig-zag reverses only the odd scan rows
//   - pixel centres are symmetric about the component origin and their span
//     matches getGridLocalHalfExtents
//   - the DMX channel search takes the first free gap, keeps a spot light in
//     one universe, lets a grid cross, and fails when nothing fits
//   - a fixture's channel range counts what it sends, disabled or on any
//     stage, and a new fixture is moved past the ranges in use
bool run_pixel_grid_layout_tests();
