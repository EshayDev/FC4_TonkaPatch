// Makes Far Cry 4 draw its 3D scene at a lower resolution, which is what makes DLSS fast.
#pragma once
#include "common.h"

// Can this version of the game do it?
bool low_resolution_is_possible();

// Draws the scene at render_size from the next frames on. An empty size switches it off.
void low_resolution_set(Size render_size, Size window_size);

