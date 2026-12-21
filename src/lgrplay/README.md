# lgrplay

`lgrplay` plays back a recorded DIS exercise. The file is a file of the MaK
data logger (`.lgr`). The program shows the exercise over the Monterey
database, as the Stealth of the MaK demo of 1997 shows it. It uses the
Performer layer of `src/porting/performer`: the scene graph and the
OpenFlight loader.

The data files are not included.

## Usage

```
lgrplay [-d datadir] [-t terrain.flt] [-s speed] [-p period] [-l] file.lgr
```

| Option | Effect |
| --- | --- |
| `-d datadir` | The folder that contains `Monterey`, `viewpoint` and `EffectsTextures`. The default is `data`. |
| `-t terrain` | The terrain, in `datadir/Monterey/Monterey`. The default is `N36_45_0W121_30_0.flt`. `N36_45_0W121_30_0.impact.flt` is smaller. |
| `-s speed` | The speed of the playback. The default is 1. |
| `-p period` | The period of the smoothing of the entities, in seconds. The default is 1, as in the MaK demo. 0 stops the smoothing. |
| `-l` | Plays the file again at its end. |

| Key | Action |
| --- | --- |
| Space | Pauses or continues |
| `+`, `-` | Doubles or halves the speed |
| `R` | Plays the file from the start |
| `L` | Turns the loop on or off |
| `S` | Turns the smoothing on or off |
| Esc | Quits |

The line at the top of the window shows the time, the speed and the camera.

## The file

The file is a sequence of records. All the values are big-endian.

| Bytes | Value |
| --- | --- |
| 0 to 3 | The length of the previous record (-2 for the first record) |
| 4 to 7 | The length of the PDU |
| 8 to 11 | 0 |
| 12 to 19 | The time of the record, in seconds (a double) |
| 20 and more | The DIS PDU, as it was on the network (DIS version 4) |

`lgrplay` uses these PDUs:

- **Entity State (1)**: the position of an entity (geocentric), its
  velocity, its acceleration, its orientation (the Euler angles of DIS from
  the geocentric axes), its angular velocity and its appearance. Between
  two PDUs, the dead reckoning gives the position and the orientation
  (the algorithms 2 to 5).
- **Fire (2)**: a flash at the muzzle. A missile also makes smoke.
- **Detonation (3)**: a flash, a fire ball and smoke. The munition entity
  of the detonation goes.
- **202**: a PDU of MaK. It is a command of the camera (see below).

### The smoothing

The updates of an entity do not come at regular times. In `montyDemo.lgr`,
the simulator of the A-10 calculated its states at 60 Hz, but the logger
received them in pairs: two updates 1 ms apart, then 33 ms without an
update. Without smoothing, the entity jumps by 2 m at each pair, and the
cockpit view shakes.

As the MaK demo, `lgrplay` smooths all the entities, with a period of 1 s:

- At an update, the entity keeps the position, the velocity and the axes
  that it shows. It goes to the dead reckoning of the update in one period.
- The position: two halves of the period, each at a constant acceleration.
  At the end, the position and the velocity are those of the dead
  reckoning. The position and the velocity do not jump.
- The axes: the turn between the axes shown and the new axes decreases at
  a constant rate to zero in the period.
- After the period, the entity follows its dead reckoning.

### The appearance

| Bits | Effect |
| --- | --- |
| 3 to 4 | The damage (3: destroyed) |
| 5 to 6 | A plume of smoke |
| 15 | Flames |
| 23 | The entity is deactivated: it is not shown |

An entity without an update for 12 s is not shown.

### The commands of the camera (PDU 202)

The code of the command is at byte 24 of the PDU. The parameters follow.
The offsets are in the axes of the body of DIS: forward, right, down.

| Code | Parameters | Camera |
| --- | --- | --- |
| 0 | A geocentric position, a heading and a pitch | A free camera |
| 1 | An offset, a heading and a pitch, an entity | On board of the entity, turned from its axes |
| 3 | An offset, an entity | On board of the entity (the cockpit) |
| 6 | A geocentric position, an entity | A fixed camera that looks at the entity |
| 7 | An offset, two entities | Behind the first entity, on the line to the second, looking at the second |
| 8 | An offset, two entities | At an offset of the first entity (on the ground), looking at the second |
| 9 | An offset, a list of entities | Behind the first entity of the list, along its axes (the chase) |

The meaning of the codes comes from their values in `montyDemo.lgr`. MaK
does not document this PDU.

In the cockpit view (code 3), lgrplay does not use the offset of the
recording. The offset (3.47, 0, -1.47) puts the eye behind the canopy of
`smart_hog.flt`, out of it. lgrplay uses the eye of the pilot of the model:
forward 5.1 m, right 0 m, down -1.18 m. This eye is 0.7 m behind the
instrument panel, above the panel and below the frame of the windscreen.
In this view, the near clipping plane is at 0.1 m (0.5 m in the other
views), because the canopy is near the eye.

## The coordinates

The geocentric positions go to the terrain:

1. The geocentric position gives the WGS 84 latitude, longitude and height.
2. The latitude and the longitude give a UTM position. The UTM zone is the
   zone of the origin of the terrain.
3. The UTM position of the origin of the terrain is subtracted.

The header of the OpenFlight terrain gives the projection (it must be 4,
UTM) and the latitude and the longitude of the origin. The directions turn
by the convergence of the UTM grid. The height is the height of the terrain.

The positions stay in double. The terrain is approximately 140 km from its
origin. At this distance, the steps of a float are 1.6 cm. With floats, the
eye moves by these steps relative to the aircraft, and the cockpit shakes.
Thus lgrplay draws the scene about the eye: the eye is at the origin, and
the terrain, the entities and the effects move by the opposite of the
position of the eye. lgrplay calculates these differences in double. The
results are small, and a float keeps them precisely.

## The models

The DIS entity type gives the model. The table is the model map of the MaK
demo. The value -1 matches all the values.

| Entity type | Model |
| --- | --- |
| `2 -1 -1 -1 -1 -1 -1` (all munitions) | `viewpoint/Patriot/patriot.flt` |
| `1 1 222 1 1 -1 -1` (T-72) | `viewpoint/t72_l3/t72lv3.flt` |
| `1 1 222 4 19 -1 -1` (SA-6 launcher) | `Monterey/Moving_models/sa6.flt` |
| `1 1 222 8 10 -1 -1` (SA-6 radar) | `Monterey/Moving_models/sa6_radar.flt` |
| `1 2 225 -1 -1 -1 -1` (US aircraft) | `Monterey/Moving_models/smart_hog.flt` |

## The effects

The effects use the textures of `datadir/EffectsTextures`:

- `flash.rgba`: the flash of a fire and of a detonation;
- `flames/f1` to `flames/f32`: the frames of the fire ball and of the flames;
- `steam.inta`: the smoke, the plumes and the trail of the missiles.

The effects are billboards that face the eye. They use the time of the
exercise: they stop when the playback pauses.
