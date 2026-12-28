// Draws the world, the car and the map.
//
// Everything goes onto a small screen of about 340 rows, which is then blown up
// by a whole number so that every game pixel is a clean square.
#pragma once

void sceneInit();
int sceneResize(int width, int height);     // returns how many real pixels make up a game pixel
void sceneBuild();                          // after the track has changed
void sceneRecolour();                       // after the theme has changed
void sceneDraw(double seconds);             // since the last frame
