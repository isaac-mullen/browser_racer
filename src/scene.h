// Draws the world, the car and the map.
//
// Everything goes onto a small screen of about 340 rows, which is then blown up
// by a whole number so that every game pixel is a clean square.
#pragma once

#include "raylib.h"
#include "sim.h"

void sceneInit();
int sceneResize(int width, int height);     // returns how many real pixels make up a game pixel
void sceneBuild();                          // after the track has changed
void sceneRecolour();                       // after the theme has changed
void sceneDraw(double seconds);             // since the last frame

// Where a car is that is on this segment of the track, or beside it.
Place placeOnGround(Vec2 pos, int segment);
double landUnder(Vector3 pos);              // how high the ground is there, roads aside
