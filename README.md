# Game made with [Lil Engine](https://github.com/DuyhaBeitz/lil_engine)
To build you need lil_engine_sdk inside project's root
![huh](https://github.com/DuyhaBeitz/psx_game/blob/master/assets/screenshot000.png)

## City builder

Add a `CityBuilder` actor and assign a PNG texture to `m_map`. Try
[`assets/city_example.png`](assets/city_example.png) for a loop with bends,
T-junctions and a four-way crossing. Use one-pixel-wide black roads on white.
Roads connect across shared edges. Diagonally touching pixels stay separate.

Each pixel covers one 8 × 8 tile. The first pixel is centered at the actor's
origin, columns advance along local +X and rows along +Z. Both roads and
sidewalks have their top at local Y = 0.5. A row of sidewalk tiles separates
building lots from the road. Corner buildings get priority where space allows.

- Change `m_seed` to reroll building colors, heights and designs.
- Toggle `m_rebuild` to reread the loaded texture after editing its pixels.
- `m_collides` controls building boxes and a single level driving surface.
  Curbs are visual. The actor owns generated geometry and rebuilds it on load.

### Vehicle queries

```cpp
// Follow the right lane, steering two units inward to the centerline.
Vector3 steering = city->GetDirectionAt(position, Road::Right, -2.0f, forward);

// Request a turn toward world +Z at a junction.
Road::Lane lane = city->GetLaneAt(position, Road::Right, 0.0f, forward, {0, 0, 1});
if (lane.valid) {
    // lane.point is on the road surface. lane.tangent is the travel direction.
}
```

Positions and directions are in world space. The side is relative to travel.
The default lane is two city units from the centerline. Positive offsets move
toward that side's curb. Pass the car's forward vector to disambiguate traffic
when crossing the centerline. The optional exit direction selects a branch on
the current tile. These queries guide local steering, so the vehicle decides
when to stop at a dead end and which turns to take. Outside a connected road
`GetDirectionAt` returns zero and `GetLaneAt` returns an invalid lane.

Run the desktop layout tests with
`cmake --build build --target city_layout_tests && ./build/city_layout_tests`.
