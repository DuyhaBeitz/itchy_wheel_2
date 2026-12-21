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

### Cars and traffic

The game starts four cars on `city_example.png` if the scene has no cars
and the city has collisions enabled. The camera follows the taxi. Placing
your own `Car` actors in the editor replaces the demo traffic.

Place a car about 0.8 units above a lane, with its local +Z pointing along
the road. For the default example city, try (40, 1.3, 26) with +90° yaw.
Enable simulation to drive. Select a powered vehicle in `m_model`. The
pack manifest provides the chassis and wheel mounts. The engine generates
the chassis hull. On six-wheel trucks the rear pairs share a simulated axle.

- `m_autopilot` enables steering and speed control. Manual cars still report
  their positions. Set `m_cruise_speed` to zero for stopped traffic.
- `m_side` selects left- or right-hand driving. Speeds are in units per second.
- `m_check_distance` controls how far the driver looks beyond the nose.
  `m_clearance` sets the stopping gap. Moving cars leave extra space.
- `m_overtakes` enables passing slower cars on clear straights.
  `m_pass_offset` shifts toward the opposite lane, from −2 to −4 units.
- `m_headlights` enables the two spotlights.

A car binds to the first city it finds. Use `car->SetCity(*city)` to select
one explicitly. Other vehicles can participate by reporting during each
simulation update. All drivers read the previous simulation frame, even
if another driver has already reported. A missed report expires when the
city publishes the next snapshot. Paused layout updates preserve it.

```cpp
city->RegisterCar({GetID(), center, forward, halfLength, halfWidth, speed});
if (!city->IsFree(probePosition, radius, GetID())) {
    // Another vehicle's footprint intersects the probe in the XZ plane.
}
```

`GetCarAt` returns the nearest matching footprint and `GetCar` looks up
a UUID. Returned pointers are valid until the next snapshot. Traffic queries
cover reported vehicles only. They do not test buildings or arbitrate
right of way at junctions.

Run the desktop tests from the project root. The physics suite needs a display
and opens a hidden window.

```sh
cmake --build build --target city_traffic_tests
./build/city_traffic_tests
./build/city_traffic_tests --physics
```
