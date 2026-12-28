# Itchy Wheel — Game Design & Vision

## Game concept

Itchy Wheel is an arcade driving game inspired by endless runners such as Subway Surfers, but built around physics-driven vehicles, autonomous traffic and a procedurally generated city.

The player drives through narrow city streets, overtaking other vehicles, squeezing through gaps, avoiding collisions and anticipating traffic behavior.

Unlike traditional endless runners, obstacles are not static or follow isolated scripted patterns. Vehicles interact with each other, creating dynamic traffic situations that the player must learn to understand and navigate.

The game should be easy to learn but difficult to master.

## Core gameplay

- Drive through a continuously generated city.
- Control the vehicle's lane and throttle, potentially braking.
- Navigate traffic while avoiding collisions.
- Overtake slower vehicles and compete with other drivers for available gaps.
- Anticipate vehicle behavior and maintain momentum.
- Survive as long as possible and improve through practice.

The exact controls, scoring system, collision penalties and failure conditions are still experimental.

One possible failure condition is ending the run after three collisions.

## Learning and mastery

The central design philosophy is that enjoyment should come from learning and developing skills, rather than simply consuming new content.

Initially, players react to individual vehicles and immediate obstacles. As they improve, they learn to anticipate traffic behavior, recognize patterns and understand how vehicles influence each other.

The intended learning progression is:

1. Avoid immediate collisions.
2. Understand relative vehicle speeds and distances.
3. Recognize overtaking opportunities.
4. Anticipate other vehicles' intentions.
5. Predict interactions between multiple vehicles.
6. Maintain momentum through complex traffic situations.

Challenges should be readable, provide immediate feedback and reward acquired knowledge.

Difficulty should come primarily from increasingly interesting combinations of familiar mechanics, rather than simply increasing speed or traffic density.

## Vehicles and characters

Eventually, each vehicle type should have a recognizable driving personality.

Potential differences include:

- Acceleration and maximum speed.
- Braking behavior.
- Overtaking aggressiveness.
- Preferred following distance.
- Willingness to squeeze through narrow gaps.
- Reactions to surrounding traffic.

Vehicle behavior should be consistent enough to learn, but dynamic enough to produce varied situations.

The player may eventually be able to choose different vehicle characters, each with distinct driving characteristics.

All vehicles, including the player's vehicle, are physics-driven and share the same control interface: lane, throttle and brake. Player input and autopilot are different sources of control commands.

## City and roads

The city is procedurally generated using existing modular assets.

The environment consists of colorful, compact urban streets with buildings, vegetation and roadside objects.

Roads are intentionally narrow to encourage close vehicle interactions, squeezing and precise overtaking.

The current direction is to use two parallel lanes traveling in the same direction, with procedurally generated turns.

The city should primarily serve the gameplay rather than exploration. Repetitive architecture is acceptable because variety should emerge from road layouts, traffic behavior and vehicle interactions.

Future road features may include intersections, traffic lights, merging traffic and temporary obstacles.

Avoid manually authoring individual vehicle journeys or large amounts of level-specific content.

## Camera and presentation

The camera follows the player's vehicle from behind, elevated and offset toward the opposite side of the road.

It should provide sufficient visibility of upcoming traffic while showcasing the city and vehicle assets.

The camera should follow the intended road direction rather than being directly affected by the vehicle's physical rotation during collisions.

The visual identity is colorful, playful, stylized and compact, with pixelated rendering and expressive vehicle effects.

Driving should feel satisfying through vehicle movement, suspension, skidding, particles, sound and responsive controls.

## Procedural challenges

Traffic should generate interesting situations through interactions between autonomous vehicles.

Potential situations include:

- Overtaking slow or long vehicles.
- Multiple vehicles competing for the same gap.
- Vehicles unexpectedly slowing down for understandable reasons.
- Chain reactions caused by braking or overtaking.
- Navigating traffic lights and intersections.
- Combining several previously learned traffic behaviors.

Procedural generation should eventually balance challenge, readability and recovery opportunities.

Avoid creating unavoidable collisions, excessive waiting or situations where the correct action cannot reasonably be anticipated.

## Progression and replayability

Progression should primarily reflect the player's increasing competence.

Potential future systems include:

- Distance and personal records.
- Increasingly complex traffic situations.
- Momentum and clean-driving rewards.
- Unlockable vehicle characters.
- Seeded challenges.
- Different city districts.

These are possible directions, not established requirements.

## Design principles

- Simple controls, deep interactions.
- Prediction rather than pure reaction.
- Consistent and learnable vehicle behavior.
- Immediate and understandable feedback.
- Meaningful decisions rather than constant input.
- Emergent variety rather than excessive handcrafted content.
- Challenge without unnecessary frustration.
- Satisfying movement even without external rewards.
- Prioritize gameplay experiments over speculative features.

The game should feel like skillfully navigating the flow of traffic, not sitting in a traffic jam.

## Current development focus

The project is currently an experimental gameplay prototype.

The immediate priority is to establish whether navigating autonomous traffic with simple controls is intrinsically enjoyable and provides meaningful opportunities for learning and mastery.

The current prototype focuses on:

- Physics-driven player vehicle.
- Shared vehicle control interface.
- Existing autonomous traffic and overtaking.
- Procedural city and road generation.
- Persistent vehicle travel direction.
- Same-direction traffic.
- Road turns and camera behavior.

UI, scoring, progression, vehicle personalities, traffic lights and other additional mechanics should remain outside the current implementation scope until the basic gameplay has been validated.

This document describes the intended direction of the game. It is not an implementation checklist. Gameplay decisions should remain flexible and evolve through experimentation and playtesting.