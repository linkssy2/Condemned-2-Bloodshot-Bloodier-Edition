#pragma once
#include <cstdint>

struct WallSurfaceHit {
    float fraction=1, point[3]{}, normal[3]{};
    uint32_t surface=0, material=0, model=0, section=0, triangle=0;
    uint32_t world_owner=0;
};

// Own TU's static opaque render geometry only. No native calls, writes, cached
// pointers, fabricated polygons, or changed collision flags. A prior native
// hit remains the strict upper distance bound. Output is unchanged on failure.
bool TraceWallSurface(const float from[3],const float to[3],float max_fraction,
                      WallSurfaceHit& hit);

// Correct only the verified first-fight dumpster's missing collision material.
// Requires the live main-world brush and its authored visible mesh to match.
// Returns a surface ID only; never modifies the native collision result.
bool ResolveDumpsterSurface(uint32_t world_owner,uint32_t world_resource,
                            uint32_t polygon,uint32_t& surface);
