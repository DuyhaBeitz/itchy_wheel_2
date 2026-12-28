# Game made with [Lil Engine](https://github.com/DuyhaBeitz/lil_engine)
To build you need lil_engine_sdk inside project's root
![huh](https://github.com/DuyhaBeitz/psx_game/blob/master/assets/screenshot000.png)

## Live tuning

In the desktop game, click a car to edit its model. Click the street to
clear the selection. F2 hides or shows the panel. Releasing a slider saves
[assets/gameplay.json](assets/gameplay.json), which loads at startup.

- Throttle and brake percentages scale pedal input for the player and AI.
  Tire friction (0.5–2×) scales forward and lateral grip for both. The
  police sedan, Sedan_02, taxi and Truck_01 start at 1.2×, the rest at 1×.
  Center of mass lift is measured in meters above the base physics setting.
- AI cruise speed, clearance and overtaking apply to current and future
  drivers of that model. Each driver gets one random roll at spawn. The
  overtaking percentage determines which drivers can attempt safe passes.
- Following distance (0.5–4×) scales every model's AI clearance. Traffic
  speed (0.5–2×) scales AI cruise targets. Both apply immediately.
- Drivers preparing to pass slower traffic on a straight use a 1 m
  base gap instead of their normal clearance. Moving cars still allow
  braking space. AI squeeze controls the extra space for a lane change.
  At 0% the driver wants another 10 m ahead and behind on a one-way road.
  At 100% the driver drops that extra buffer but still checks vehicle size,
  speed and traffic closing from behind. The default is 50%.
- Traffic density changes spacing for incoming cars. 50% keeps the original
  spacing and 0% stops new spawns. Existing cars continue driving.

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
toward that side's curb. On authored maps, pass the intended heading to disambiguate traffic
when crossing the centerline. The optional exit direction selects a branch on
the current tile. These queries guide local steering, so the vehicle decides
when to stop at a dead end and which turns to take. Outside a connected road
`GetDirectionAt` returns zero and `GetLaneAt` returns an invalid lane.

Run the desktop layout tests with
`cmake --build build --target city_layout_tests && ./build/city_layout_tests`.

### Cars and traffic

The game generates a winding road lined with buildings. Both lanes travel
in the same direction. The route determines the intended direction even if
a collision spins a car around. Steering follows the selected lane through
bends. Slow down before tight turns to avoid running wide.

Hold **W / Up** to accelerate or **S / Down** to brake. Release both
to coast. **A / Left** selects the left lane and **D / Right** returns
to the right lane. Each selection persists until you change it.

The player and autopilot both use `Car::Controls` for lane, throttle and
brake. The autopilot also offsets its lane target during passes. The game
builds its own road at startup. The editor still uses authored maps and cars.

### Editor traffic

To populate a level, pause simulation and select the `CityBuilder` in the editor.

1. Set `m_target_cars` to the desired total, including existing cars on the road.
   The default is 8. Adjust `m_car_spacing` for the minimum distance between
   spawn positions (default 16 world units, minimum 12).
2. Choose `m_traffic_seed`, `m_min_cruise_speed`, `m_max_cruise_speed` and
   `m_overtake_percent`. The seed controls placement, model mix and driver
   settings independently of the buildings.
3. Check `m_populate_cars` once. It clears automatically. The editor places
   right-hand traffic on available straight sections in either direction.
   It favors roads with a turn available at the end. Drivers stop at open
   map boundaries, so review outbound placements on short roads.
   Crowded maps may fit fewer cars than requested.
4. Move, swap or delete individual cars and save the scene. The cars are
   ordinary actors. The population controls reset on reload. Running the
   action again only fills vacancies. Lowering the target never deletes cars.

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
- `m_overtakes` enables passing on clear straights when the follower has a
  higher cruise target, even after matching the lead car’s speed. Manual
  vehicles report their measured speed as their target.
- On the one-way road, drivers look for slower vehicles through a queue,
  change lanes when the adjacent lane has room, and stay there until
  blocked again. They can pass multiple cars without a gap between them.
- On two-way maps, drivers return to their lane. A pass can extend
  through a junction when the lane continues straight and the driver sees
  no traffic on either side approach. For passing, the forward box extends
  at least 1.65 seconds ahead at the higher of current and cruise speed.
  The driver checks for space beyond the lead car before pulling out,
  watches for oncoming traffic and can merge back early if the lane is free.
  The car being passed eases off to help the overtaker return.
  `m_pass_offset` shifts toward the opposite lane, from −2 to −4 units.
- `m_headlights` enables the two spotlights.

At T-junctions and crossroads the city compares approach distances once per
traffic snapshot. Equal distances use actor IDs to break ties. Other drivers
wait behind the junction until the crossing vehicle clears it. A stopped
queue across the exit can delay entry.

A car binds to the first city it finds. Use `car->SetCity(*city)` to select
one explicitly. Other vehicles can participate by reporting during each
simulation update. All drivers read the previous simulation frame, even
if another driver has already reported. A missed report expires when the
city publishes the next snapshot. Paused layout updates preserve it.

```cpp
city->RegisterCar({GetID(), center, forward, halfLength, halfWidth, speed, desiredSpeed});
// Find the first vehicle along an oriented box in the XZ plane.
auto* lead = city->GetCarInBox(boxCenter, forward, halfLength, halfWidth, GetID());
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

### Game rendering

The camera follows the player from above and behind, offset to the left.
It looks ahead along the road and turns smoothly through bends. **N** switches between day and night.
**1** toggles normal creases, **2** toggles
depth silhouettes, and **O** cycles black, plum, navy and white. Set any
raylib RGBA color in `CityLook::outline.color` for custom ink. Normals are
reconstructed from scene depth, so texture details and HUD text stay clean.
Outlines narrow with camera depth from 4 to 22 city units. Distant outlines
use a single screen pixel even when the color grid uses larger blocks.

Edit `include/CityLook.hpp` for the two palettes. Sun and shade multiply
linear RGB, and sky sets the background color. The Sunny preset uses
the ratio of lit to base luminance, a threshold of 0.9, a transition
width of 0.2 and 0.01 added scene color. Lighting levels of zero preserve
the smooth transition. Set two or more for discrete bands. Channel levels
control final RGB posterization.

The grid targets 270 to 540 vertical pixel rows, adjustable with
`minPixelRows` and `maxPixelRows`. Distant pixels stay at least two screen
pixels wide. Each doubling of depth starting at `nearDistance` halves
the block width until the cap is reached. At 1080p this gives 4 and 2
pixel blocks. At 720p the two limits give a fixed 2 pixel grid.
The closest of five depth samples protects foreground edges.
HUD elements bypass this pass.

The game target builds the SDK's single-header Lil3D implementation with
the lighting calculation from `assets/shaders/toon.glsl`. CMake checks
the replacement points when the SDK changes. Both regular meshes and
instanced meshes use the same light bands and hard shadow maps. The editor
keeps its standard lighting. `assets/shaders/city.frag` samples the scene
color and depth using desktop GL 3.3 or WebGL 2.

The web archive must match the SDK headers, including texture particles,
font unloading, and touch input. To use a separately built Basic backend
archive, pass `-DLIL_WEB_ENGINE_ARCHIVE=/path/to/liblil_engine.a` to
`emcmake cmake -S . -B web-build -DPLATFORM=Web`, then run
`cmake --build web-build --target game`. Serve the output via HTTP.
