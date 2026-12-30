// Roads through the mountains: rock walls and cliffs beside them, and tunnels.
#pragma once

#include <vector>

#include "land.h"
#include "mesh.h"
#include "sim.h"

// How far from the middle of the road its own ground reaches on one side, up to `most`
// metres past the kerb: not beyond where another road is closer, nor so far round the
// inside of a bend that it would fold over. 0 if another road covers the kerb there.
double reachOf(const Track& track, const RoadPoint& p, int side, double most);

// The ground on one side of a mountain road. It is level next to the kerb and as far as a
// driver has to look across it to see round a bend. Beyond that it climbs in a wall or drops
// in a cliff. `ledges` gets spots on top of the walls where something can grow.
void layMountain(MeshBuilder& mesh, const Land& land, const Track& track, const Road& road, int side, std::vector<Vector3>& ledges);

// Every tunnel of a road, with a face of rock at both ends. Its lamps go to `lamps`.
void buildTunnels(MeshBuilder& stone, MeshBuilder& wild, const Land& land, const Road& road, std::vector<Vector3>& lamps);
constexpr double TUNNEL_LAMP_GAP = 16;  // metres, the same as in shaders.h
constexpr double TUNNEL_VERGE = 0.8;    // from the kerb to a wall
inline double tunnelHalf(const RoadPoint& p) { return p.edge + TUNNEL_VERGE; }     // from the middle to one

// A band round the inside of a tunnel that is so wide, built at the origin and facing along x.
void buildRing(MeshBuilder& mesh, double half);
