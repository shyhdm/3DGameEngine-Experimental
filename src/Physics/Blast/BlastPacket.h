#pragma once
#include <cstdint>
#include <vector>
// Fixed layout shared only with the isolated authoring process.
struct BlastPoint {float x,y,z,nx,ny,nz,u,v,tx,ty,tz,tw,u1,v1,u2,v2,r,g,b,a;};
static_assert(sizeof(BlastPoint)==80);
struct BlastEdge {uint32_t a,b; float area; float center[3]{},normal[3]{};};
struct BlastPacket {
    static constexpr uint32_t inputLimit=98304, outputLimit=393216;
    uint32_t count,parts,edges,ends[33];
    float shellDepth;
    BlastEdge links[512];
    BlastPoint points[outputLimit];
    // Input and output use triangle order. The cooker compacts degenerate faces.
    uint32_t slots[outputLimit/3];
    int32_t cuts[outputLimit/3];
};
#ifdef BLAST_COOKER
using Vertex=BlastPoint;
struct ModelData {std::vector<Vertex> vertices;std::vector<uint32_t> indices;};
#endif
