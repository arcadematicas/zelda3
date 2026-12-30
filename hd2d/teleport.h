// For finding faults: from room to room of a dungeon by a key, without walking. Only with HD2D_ROOMS=1.
#pragma once
// by: 1 the next room of the dungeon map, -1 the one before. What is to be said about it goes to `to`.
void Hd2dRooms_Step(int by, char *to, int size);
