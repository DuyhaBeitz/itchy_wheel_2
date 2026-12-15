#pragma once

#include <raylib.h>
#include "HUD.hpp"

class Player;

namespace Game {
    void Init();

    void SetCamera(Camera& camera);
    Camera& GetCamera();

    HUD& GetHUD();
}