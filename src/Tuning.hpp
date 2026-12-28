#pragma once

#include <raylib.h>
#include <vector>

class Car;

namespace Tuning {
void Load();
void Apply(Car& car);
float Density();
void Draw(Rectangle viewport, Camera camera, Car& player, const std::vector<Car*>& traffic);
}
