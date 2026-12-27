# Legacy OpenGL Demo Collection

A collection of classic OpenGL/GLUT demonstration programs showcasing various graphics techniques and effects from the early era of 3D computer graphics.

![data/screen.png](data/screen.png)
## Overview

This project contains several vintage OpenGL demos originally developed by Silicon Graphics, Inc. and other contributors in the 1990s. These demos demonstrate fundamental 3D graphics concepts using the fixed-function OpenGL pipeline and GLUT (OpenGL Utility Toolkit).

## Demos Included

### 🐟 Atlantis
An underwater scene featuring animated marine life including sharks, whales, and dolphins swimming in a 3D environment. Originally created by Silicon Graphics, Inc.

### 🎾 Bounce
An interactive 3D bouncing ball simulation with a graphical user interface. Features trackball rotation controls and real-time physics.

### 🦋 Buttonfly
A graphical menu/button system with IRIS GL compatibility layer. Includes its own parser and event handling system.

### 🎮 Demos Collection
A collection of smaller demos including:
- **bounce**: Ball physics demonstration
- **glutplane**: Airplane graphics demo
- **scube**: Spinning cube demonstration
- **stars**: Starfield effect
- **maze**: 3D maze navigation demo
- **reflection**: Stencil buffer reflections

### 🌀 Distort
Real-time image distortion effects including ripple and rubber-like deformations. Demonstrates texture manipulation techniques.

### 🧩 GL Puzzle
An interactive 3D puzzle game with trackball controls for manipulating pieces.

### 💡 Ideas
SGI "Ideas" logo demonstration featuring various 3D objects including lamps, holders, and animated logo elements.

### 🐛 Insect
An animated 3D insect simulation originally developed by Silicon Graphics, Inc. Features:
- Realistic multi-legged insect with articulated body parts
- Smooth walking animation with procedural leg movement
- Interactive camera controls (follow mode, free rotation)
- Checkered ground plane with customizable colors
- Shadow rendering for depth perception
- RGB color mode with indexed color palette simulation
- VSync support for smooth frame limiting

**Note**: This demo has been ported from the original X11/GLX implementation to work with GLUT on Windows using OpenGL legacy mode. The color system uses an in-memory palette that simulates the original indexed color mode while rendering in RGB mode for modern compatibility.

### 🎢 Roller Coaster
A 3D roller coaster simulation with camera following the track path. Includes custom matrix transformations.

### 🎨 Smooth
A sophisticated 3D model viewer supporting OBJ/MTL file formats. Features:
- Multiple rendering modes (wireframe, flat, smooth)
- Material and texture support
- Model manipulation with trackball controls
- Performance statistics
- Normal visualization

### 🏍️ Cycles
A solo or multiplayer motorcycle game where players navigate a maze while avoiding trails left by other players. Points are awarded for speed and causing others to crash.

### 🚀 Enterprise
A space shooter game inspired by classic arcade titles. Features:
- Player-controlled spaceship with movement and shooting mechanics
- Enemy ships with basic AI behavior
- Starfield background for depth effect
- Score tracking and game over conditions

### 🏎️ Road
A pseudo-3D racing game with a first-person perspective. Features:
- Player-controlled car navigating a winding road
- Scrolling road and roadside objects for depth illusion
- Basic collision detection and scoring system

### 🎆 Plasma
Various 2D retro demos effects using glDrawPixels for rendering.
- Plasma effect
- Shade bobs
- metaballs
- unlimited bobs

### 🌪️ Flip 

A conversion of Silicon Graphics IRIS GL "flip", using porting/iris2ogl.c for OpenGL rendering and GLUT for windowing. It can read and display 3D models in the binary flipobj format.


### . 🪐˖ Space
A simulation of the Solar System and the Milky Way galaxy. Features:
- Realistic planetary and lunar orbits
- Texture-mapped surfaces for planets and moons
- Interactive camera controls for navigation
- On-screen information display
- Autopilot mode for automatic navigation
- Time control for accelerating or decelerating simulation time

### 🗂️ FSN
SGI's 3D File System Navigator, the file browser of the "It's a UNIX system!" scene in Jurassic Park. It was rebuilt from the original IRIX binary (no source code was ever published) and ported to OpenGL/GLUT. Features:
- Directories as platforms in a receding tree, files as boxes: height shows size, color shows age
- Click to fly to a directory or file, with the original zoom animation and spotlight
- Mouse "joystick" movement, back and reset
- Overview window: a top view of the whole tree to jump anywhere
- The original landscapes: grass, indigo, desert, ocean and space

See [src/fsn/README.md](src/fsn/README.md) for how it was rebuilt and the controls.

### 🤖 Mekton
SGI's 1996 mech combat demo built on IRIS Performer, rebuilt from the IRIX executable: `mekton` is the game (mechs, flight, plasma guns, cameras, HUD, instrument panel and radars), `mekton_view` a viewer for its scenes. The undocumented Performer binary format (`.pfb`) was rebuilt from the loader inside the executable. Viewer features:
- Mechs, arenas, colony and city scenes with their textures and materials
- Animated sequences (explosions) and the scrolling waterfall
- Orbit, zoom, pan, wireframe, texture and lighting toggles

See [src/mekton/README.md](src/mekton/README.md) for the file format and the controls. The Mekton data files are not included.


### ✈️ Certain Impact
Paradigm Simulation's 1996 World War I air combat game built on Vega and IRIS Performer, rebuilt from the IRIX executable: `cimpact` is the game, `cimpact_view` a viewer for its models and terrain. Vega's undocumented "fast" format (`.fst`) was rebuilt from the loader inside the executable, and a small compatibility layer stands for the parts of Vega the game uses (application definition file, objects and scenes, intersections, paths, DIS appearances). Game features:
- Six biplanes (Fokker D VII, Fokker Dr I, Albatros D III, Sopwith, Fe2b, American Standard) with the original flight model: taxiing, take-off, stalls, landings
- German or Allied side: protect or stop the supply train, destroy the blockades, the bridge, the ships, the blimp
- Battle regions with enemy fighters, flak cannons and fuel, ammo and repair balloons
- Machine guns with tracers, bombs, explosions, damaged buildings
- Cockpit with working instruments and map, follow, train and dying views
- Selection screen, intro and instruction pages, three skill levels

See [src/cimpact/README.md](src/cimpact/README.md) for the controls, the data layout and the file format. The Certain Impact data files are not included.


### 🛩️ F-18 (Performer / EasyScene)
A 1996 F-18 demo built on IRIS Performer 2.2 and Coryphaeus EasyScene. `f18` runs the EasyScene scripts of the demo (pipes, channels, objects, keys and modules) with its flight rebuilt from the executable: the F-18 flown with the mouse, the chase, side and cockpit views, crashes, the green head up display with its pitch ladder and heading tape, a radar, five enemies flying their routes, the guided missiles that shoot them down, and the effects: explosions, debris, missile exhaust, black smoke, burning wrecks and `f18_view` is a viewer for its models, terrains and cockpit, stored in Coryphaeus' Designer's Workbench format (`.dwb`), whose loader was rebuilt from `pfdLoad_dwb` inside the IRIX executable. Viewer features:
- F-18, MiG-27, missile, wrecks, control tower, cockpit and the two terrains, with their textures decrypted as the demo does
- Levels of detail switched on the eye distance, decal layers, materials
- Orbit, zoom, pan, wireframe, texture, lighting and LOD toggles

See [src/f18/README.md](src/f18/README.md) for the file format and the controls. The F-18 data files are in `data/f18`.

### 🛫 Perfly (IRIS Performer 2.0)
The database fly-through of IRIS Performer 2.0. Its original sources and the code shared by the Performer samples are built unchanged, on a Performer compatibility layer over OpenGL and freeglut (`src/porting/performer`). Its scene graph and its `.pfb` and `.dwb` loaders are shared with Mekton and the F-18 demo. Features:
- Loads `.pfb` (Mekton), `.dwb` (F-18), `.obj` (Wavefront), `.flt` (OpenFlight 11 to 15.x, with the animated groups) and `.cflt` (the compressed OpenFlight of the SGI demos: Hong Kong, Macau) files
- Trackball, drive and fly motion with collisions
- The vehicles on the `.path` files of a later perfly, and the routes of the SGI demos (`*PF` comments of OpenFlight: tours of the eye and traffic)
- The GUI panel of libpfutil: buttons, menus, switches, sliders
- Earth/sky modes, fog, time of day, eye or sun lighting
- Draw styles (points, lines, dashed, haloed, hidden, scribed), statistics, scene-graph display, snapshots
- Several channels side by side

See [src/perfly/README.md](src/perfly/README.md) for the options, the controls and what differs from Performer.

### lgrplay

`lgrplay` plays back a recorded DIS exercise (a `.lgr` file of the MaK data logger) over the Monterey database, on the Performer layer:

- The entities on their models, with the model map of the MaK demo, and their dead reckoning
- The geocentric positions go to the terrain through UTM, from the origin in the OpenFlight header of the terrain
- The fires, the detonations, the flames and the smoke, with the textures of `EffectsTextures`
- The camera of the recording (the camera commands of the Stealth)

See [src/lgrplay/README.md](src/lgrplay/README.md) for the file format, the options and the keys. The data files are not included.


## Prerequisites

- **CMake** 3.26.0 or higher
- **vcpkg** (for dependency management)
- **Visual Studio 2022** (on Windows) or compatible C/C++ compiler
- **OpenGL** compatible graphics card and drivers
- **FreeGLUT** 3.4.0 or higher (automatically installed via vcpkg)

## Building the Project

### Windows (Visual Studio)

1. **Setup vcpkg** (if not already installed):
   ```powershell
   git clone https://github.com/Microsoft/vcpkg.git
   cd vcpkg
   .\bootstrap-vcpkg.bat
   ```

2. **Set the VCPKG_ROOT environment variable**:
   ```powershell
   $env:VCPKG_ROOT = "C:\path\to\vcpkg"
   ```

3. **Clone and configure the project**:
   ```powershell
   git clone <repository-url>
   cd legacy_opengl_demo
   cmake --preset windows
   ```

4. **Build the project**:
   ```powershell
   cmake --build out/build/windows --config Debug
   ```

   Or open the generated solution file in Visual Studio:
   ```
   out/build/windows/OpenGL_Glut_Legacy_Demos.sln
   ```

### Portable Windows release (x64)

The **Windows release** GitHub Actions workflow builds and checks a portable ZIP
using Visual Studio 2022. It runs on pull requests, manually with **Run workflow**,
and when a version tag such as `v1.0.0` or `v1.1.0-rc.1` is pushed.
Each run provides a `windows-x64-release` artifact containing the ZIP and its
SHA-256 checksum. Version tags also create a **draft** GitHub Release with those
files attached; review the draft before publishing it. Re-running a tag can
update its draft, but will not overwrite a published release.

Extract the entire ZIP and double-click `Start-Demos.cmd`. The launcher sets the
working directory so Buttonfly can find its menus, models and textures. To run
an individual demo, open a terminal in the extracted directory and run, for
example, `.\demos\atlantis.exe`. Do not move the executables out of the package.

FreeGLUT and the MSVC runtime are statically linked in this configuration:
the destination PC needs neither vcpkg, Visual Studio nor a separate FreeGLUT
installation. A working OpenGL graphics driver is still required. Mekton and
Certain Impact still require their separately obtained data files, which are
not included in the archive.

To produce the same ZIP locally, set `VCPKG_ROOT` as above, then run:

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --parallel
cpack --config out/build/windows-release/CPackConfig.cmake -C Release -B out/packages
```

The workflow pins vcpkg to the registry baseline in `vcpkg-configuration.json`
and uses the project's pinned FreeGLUT overlay. Update the workflow's vcpkg
commit together with that baseline.

### Linux/macOS

1. **Install dependencies**:
   ```bash
   # Ubuntu/Debian
   sudo apt-get install cmake build-essential freeglut3-dev

   # macOS (with Homebrew)
   brew install cmake freeglut
   ```

2. **Build the project**:
   ```bash
   mkdir build
   cd build
   cmake ..
   cmake --build .
   ```

## Running the Demos

After building, executables will be located in the build output directory:

```powershell
# Windows
.\out\build\windows\src\atlantis\Debug\atlantis.exe
.\out\build\windows\src\insect\Debug\insect.exe
.\out\build\windows\src\smooth\Debug\smooth.exe
.\out\build\windows\src\bounce\Debug\bounce.exe
# ... etc
```

### Model Viewer Usage (Smooth)

The smooth model viewer can load OBJ files with accompanying MTL material files:

```powershell
.\smooth.exe path\to\model.obj
```

Sample models are included in the `data/` directory:
- `cube.mtl` / OBJ
- `teapot.mtl` / OBJ
- `dolphin.mtl` / OBJ
- And more...

## Controls

Controls vary by demo. Common patterns:

- **Mouse**: Rotate/pan/zoom the view
- **Keyboard**: 
  - `ESC`: Exit
  - Various keys for demo-specific features
  - Check source code for specific bindings

## Project Structure

```
legacy_opengl_demo/
├── CMakeLists.txt           # Main build configuration
├── CMakePresets.json        # CMake presets for different platforms
├── vcpkg.json              # Dependency management
├── data/                   # Models, textures, and resources
│   ├── *.mtl              # Material files
│   ├── *.rgb              # SGI RGB texture files
│   └── buttonfly/         # Buttonfly menu resources
└── src/                   # Source code
    ├── atlantis/          # Atlantis demo
    ├── bounce/            # Bounce demo
    ├── buttonfly/         # Buttonfly system
    ├── demos/             # Mini demos collection
    ├── distort/           # Distortion effects
    ├── fsn/               # 3D File System Navigator
    ├── gl_puzzle/         # 3D puzzle game
    ├── ideas/             # SGI Ideas demo
    ├── insect/            # Insect animation demo
    ├── mekton/            # Mekton game and scene viewer
    ├── cimpact/           # Certain Impact game and model viewer
    ├── f18/               # F-18 demo and viewer
    ├── perfly/            # Performer 2.0 perfly and its common code, unchanged
    ├── lgrplay/           # Playback of a recorded DIS exercise (.lgr) on the Performer layer
    ├── porting/performer/ # IRIS Performer layer: scene graph, .pfb, .dwb, .flt and .cflt loaders, libpfutil, libpfui, libpfdu
    ├── porting/vega/      # Paradigm Vega layer and its .fst loader (Certain Impact)
    ├── porting/easyscene/ # Coryphaeus EasyScene layer and the .drt files (F-18)
    ├── libtk/             # TK toolkit (X11/GLX to GLUT port)
    ├── roller_coaster/    # Roller coaster simulation
    └── smooth/            # Model viewer
```

## Credits

- **Silicon Graphics, Inc.**: Original developers of many of these demos
- **Mark J. Kilgard**: GLUT library and various demos
- **Nate Robins**: Model viewer (smooth) and GLM library
- **Various contributors**: Additional demos and utilities

## License

These demos retain their original licenses as specified in the source files. Most are provided "AS-IS" under permissive licenses from Silicon Graphics, Inc. and other contributors. See individual source files for specific copyright and license information.

## Historical Note

These demos represent an important period in computer graphics history when OpenGL was revolutionizing 3D graphics programming. While modern OpenGL uses programmable shaders instead of the fixed-function pipeline shown here, these demos remain valuable for:

- Learning fundamental 3D graphics concepts
- Understanding the evolution of graphics APIs
- Studying classic rendering techniques
- Educational purposes
- Nostalgia and historical preservation

## Porting Notes

### libtk Library (X11/GLX to GLUT)

The **libtk** library has been ported from X11/GLX to GLUT for Windows compatibility. Key changes include:

#### Color System Migration
- **Original**: Used indexed color mode (`glIndexi()`) with hardware color palette
- **Ported**: Simulates indexed colors in RGB mode using an in-memory palette array
- **Implementation**: `glIndexi_compat()` function translates color indices to RGB values via `tkGetColorRGB()`
- **Compatibility**: Functions like `tkSetOneColor()`, `tkSetRGBMap()`, `tkSetGreyRamp()`, and `tkSetFogRamp()` maintain the original API

#### Window Management
- **Original**: X11 `XCreateWindow()` and GLX context creation
- **Ported**: GLUT `glutCreateWindow()` with display mode conversion
- **Callbacks**: All X11 event handlers converted to GLUT callback wrappers (`glutDisplayFunc`, `glutReshapeFunc`, `glutKeyboardFunc`, etc.)
- **Mouse Tracking**: Custom mouse position tracking added since GLUT doesn't provide direct position queries

#### Cursor Support
- **Original**: X11 custom cursor creation and management
- **Ported**: Maps cursor IDs to GLUT predefined cursors (`GLUT_CURSOR_LEFT_ARROW`, etc.)
- **Limitation**: Custom cursor bitmaps not supported, uses closest GLUT equivalent

#### Display Lists
- Window type flags (`TK_INDEX`, `TK_RGB`, `TK_DOUBLE`, etc.) converted to GLUT equivalents
- Z-buffer, double buffering, and direct rendering modes preserved
- Overlay planes support limited (GLUT has minimal overlay support)

#### Frame Rate Control
- Added VSync support via WGL extensions (`wglSwapIntervalEXT`) on Windows
- Prevents excessive frame rates when VSync is unavailable in driver settings
- Maintains smooth animation at monitor refresh rate

### Insect Demo Conversion

The insect demo required additional modifications:
- All `glIndexi()` calls replaced with `glIndexi_compat()` for RGB mode compatibility
- Color initialization moved earlier in startup sequence
- Display mode changed from `TK_INDEX` to `TK_RGB|TK_DOUBLE|TK_DIRECT|TK_DEPTH`
- Include order fixed: `windows.h` must precede OpenGL headers to define `WINGDIAPI` and `APIENTRY` macros
- Checkered floor rendering modified to draw both colors instead of using background transparency
- Screen resolution variables made dynamic (`actualScreenWidth`, `actualScreenHeight`)

These changes preserve the original visual appearance and behavior while enabling the code to run on modern Windows systems with current OpenGL drivers that no longer support hardware indexed color modes.

## Contributing

Contributions are welcome! Please ensure that:
- Code compiles without warnings
- Existing functionality is preserved
- Changes are documented

## Support

For issues or questions, please open an issue on the project repository.

---

*These classic demos have been preserved and modernized to build with contemporary build systems while maintaining their original visual charm and educational value.*
