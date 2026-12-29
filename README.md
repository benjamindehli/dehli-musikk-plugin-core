# Dehli Musikk plugin core

The code the Dehli Musikk audio plugins share, so all of them use the same single copy. It comes in two parts. The DSP is plain C++17 that needs only the standard library. The look and the controls are a JUCE module. Everything is in the `dm` namespace.

## What is in it

- **The output stage** (`include/dm/dsp/OutputStage.h`): nine ways to keep a mix within full scale, from a plain soft clipper to a lookahead limiter. Every one of them stays within full scale however hard it is driven.
- **The alias-free curves** (`Curves.h`): Soft, Hard, Asymmetric and Fold with their aliases far under the harmonics, for a plugin that can spare 18 samples of latency.
- **Console** (`Console.h`): a console's mix bus, measured from a real chain of a transformer, a bus compressor and a tape stage.
- **Cassette** (`Cassette.h`): a four-track cassette recorder with Dolby B, measured from a real deck.
- **Preamp** (`Preamp.h`): one channel of a transistor PA mixer driven from its microphone input, measured from a real one.
- **Filters** (`Filters.h`): the first and second order sections and the antialiased curve step the machines are built from.

[docs/output-stage.md](docs/output-stage.md) describes each machine, how the measured ones were measured and fitted, and why the limiter looks ahead.

The `dm_gui` JUCE module (`modules/dm_gui`), in `dm::ui`, has the look the plugins share:

- **The look and feel** (`LookAndFeel.h`): the knob, the fader, the lamp caps, the combo box, the standalone's title bar and the fonts, and the shading the panels are drawn with, such as the recess round a screen and the pocket behind a group. A plugin can also light its panel: a key light across the window, a glow from lit knobs and lamps, longer knob shadows and a fine brushed texture. It is off until the plugin turns it on with `setPanelLit`, and a lit panel paints the light under its controls with `paintControlLight`. A control repaints only its own bounds, so the plugin calls `repaintChangedLight` from a timer, which repaints the panel as far as the light of each knob or lamp that has changed reaches. A lamp or a meter that paints its own ground takes it from `paintBackdropFromParent`, which copies a picture the look and feel keeps until the light behind the control changes, so a control that redraws on every frame costs little more lit than unlit. The texture is one seamless tile laid across the whole window, so each channel shows its own lines, and each channel keeps a picture of its background with its part of the texture in it. A panel other than a channel gets the same texture from `paintPanelTexture`, with its lines running down or across. A plugin calls `windowResized` from its window's `resized()`, and a drag of the window's corner is then painted unlit, with the light back once the drag stops, since a lit panel makes each full repaint about three times as slow.
- **The controls** (`Controls.h`): a knob, captioned or bare, a segment readout, a level meter, a stereo output meter and an activity lamp. A knob can leave Left and Right to the panel it sits in with `setLeftRightPassedOn`, so a plugin can move the focus across a grid of controls with them while Up and Down still change the value.
- **The focus mark** (`FocusIndicator.h`): white corners round the control that has keyboard focus. A plugin adds a `FocusIndicator` as the last child of its editor. It shows when the keyboard moves the focus, goes away at the next click and stays away while the focus comes back to where the click left it, as it does when a menu closes, follows a control while its panel scrolls, and is cut to the part of the control that can be seen.
- **The lamp buttons and the palette** (`Theme.h`): a button drawn as a lit plastic cap, which stands above the panel while it is off and sits level with it while it is on, a switch drawn as a letter on a screen, the colours, the colour each output machine lights in, and the grain laid over the panels.
- **The paint cache** (`PaintCache.h`): a control's last two looks, kept as pictures, so a window full of controls is redrawn by copying those pictures.

## Using it

A plugin pins one commit of this repository and checks it against its SHA-256, the same way it pins JUCE, so the code only changes when the plugin chooses to move to a newer commit:

```cmake
include(FetchContent)
FetchContent_Declare(dm_plugin_core
    URL      https://github.com/benjamindehli/dehli-musikk-plugin-core/archive/<commit>.tar.gz
    URL_HASH SHA256=<hash of that archive>)
FetchContent_MakeAvailable(dm_plugin_core)

target_link_libraries(MyPlugin PRIVATE dm::plugin_core dm::dm_gui)
```

`dm::dm_gui` is there only when JUCE has been added before the library, and a plugin compiles it with its own JUCE settings, as it does JUCE's own modules. Linking it links `dm::plugin_core` too, since the machine colours are keyed by `dm::ClipType`. Include it as `<dm_gui/dm_gui.h>`.

To change the library and a plugin together, point the plugin at a local checkout, which then takes the place of the pinned archive:

```sh
cmake -B build -DFETCHCONTENT_SOURCE_DIR_DM_PLUGIN_CORE=../dehli-musikk-plugin-core
```

Built as part of a plugin, the DSP compiles with the library's own warnings switched on as plain warnings, so they show and the build carries on, and only the library itself is built. The GUI module is compiled as part of the plugin, so it gets the plugin's warnings.

## Building and testing it on its own

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Warnings are errors when the library is built on its own. With `-DDM_PLUGIN_CORE_SANITIZE=ON`, the library and its tests are built with the address and undefined behaviour sanitizers.

The GUI module's test needs JUCE, so it is off by default. With `-DDM_PLUGIN_CORE_GUI_TESTS=ON`, JUCE is downloaded at the commit `CMakeLists.txt` pins, or taken from `-DJUCE_PATH`, and the test paints every control into an image in memory, off screen. On Linux it needs the headers JUCE's graphics use, which `.github/workflows/platform.yml` lists.

The output stage's test also builds with a single compiler command:

```sh
c++ -std=c++17 -I include tests/output_stage_test.cpp src/dsp/*.cpp
```

The C++ is formatted with clang-format 23.1.1 in the stock LLVM style, and the docs, the readme and the workflows with the prettier pinned in `package-lock.json`. CI checks both. It builds and tests on Linux, macOS and Windows, with macOS in a workflow of its own so it can be run again as soon as it ends. GitHub often finds no macOS machine for it, and when a job ends without running a step, a third workflow runs it again, twice at most.

## Licence

GNU Affero General Public License, version 3. See [LICENSE](LICENSE).
