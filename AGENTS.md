# Itchy Wheel

This is a small driving prototype for testing how readable and enjoyable
traffic is on narrow city streets. Keep changes focused on the requested
experiment. Ask before making consequential gameplay or architecture choices
that the request leaves open.

## Working in the project

- Read the relevant implementation before adding abstractions. Reuse the
  modular city assets, lane queries, traffic snapshot and vehicle physics.
- Keep player input and autopilot as sources of the same car controls.
  Keep the intended route independent of the physical chassis rotation.
- The game builds a rolling road at runtime. Keep generation bounded and
  preserve the same geometry in overlapping sections. The editor and tests
  also use authored PNG maps with intersections and two-way traffic.
- Keep unrelated mechanics, UI and progression out of prototype changes.
  Avoid editing the bundled engine SDK or generated build files.

## Desktop verification

Run from the repository root with the bundled Lil Engine SDK. Configure
with `cmake -S . -B build` if needed. Build and run the relevant targets.

```sh
cmake --build build --target game city_layout_tests city_traffic_tests
./build/city_layout_tests
./build/city_traffic_tests
./build/city_traffic_tests --physics
```

The physics suite needs a display and uses a hidden window. For camera or
input changes, also run `./build/game` and check the driving view.
