# How to Build Solar2D's Android Software

## Setup

To check out repository on proper branch use this command:
```bash
git clone --recurse-submodules -j8 https://github.com/coronalabs/corona.git
```

To run and debug Solar2D for Android create directory `platform/test/assets2` and put your project there (`platform/test/assets2/main.lua` must exist).

## Android Studio

Currently Solar2D for Android is built with Gradle build system. It is well integrated with Android Studio or IntelliJ IDEA (pro or community) which can be used as IDE. To do this open, start the IDE, in welcome Window click "Open existing Android Studio project" and select `platform/android` directory.

__WARNING:__ Do not update Android Plugin if requested. It would break the build.

### Setting up plugins

To set up all plugins in `build.settings` run `setUpCoronaAppAndPlugins` Gradle task. This will download all plugins and rewrite the `AndroidManifest.xml` with values required provided by plugins. To run Gradle task from Android Studio press "Execute Gradle Task" button, which has icon of an elephant, in Gradle tool window (View -> Tool Windows -> Gradle).

### Running a Gradle task

To run a gradle task in Android Studio, do the following:
1. Open the Gradle panel (it can be also opened via menu View -> Tool Windows -> Gradle)
2. Press "Execute Gradle Task" button
3. Paste or type gradle job name and press Enter

![Android Studio Screenshot](https://i.imgur.com/ysKdRi9.png)

Alternatively, you can double tab the Ctrl key on keyboard to show the "Run Anything" window, then type `gradle`, followed by space and desired gradle target to achieve same result as in step &#35;3.

## Link-time optimization

Native libraries can be built with ThinLTO. It is off by default:

```bash
./gradlew -Psolar2dLto=true ...
```

## OpenGL ES 3

Apps get an OpenGL ES 3 context, or OpenGL ES 2 on devices without it. Shaders and plugins written for OpenGL ES 2 work in both. To only ever ask for OpenGL ES 2:

```lua
settings = { android = { backend = "gles2" } }
```

## Vulkan

The native libraries can include the Vulkan backend. It is off by default:

```bash
./gradlew -Psolar2dVulkan=true ...
```

Shaders are translated on the device, by the shaderc that comes with the NDK as source. The first build compiles it for each ABI, which takes a few minutes and writes to `sources/third_party/shaderc` in the NDK.

An app still renders with OpenGL unless its `build.settings` asks for something else:

```lua
settings = { android = { backend = "wantVulkan" } }
```

With `"wantVulkan"` the app falls back to OpenGL before Android 10, or when Vulkan does not start. `"requireVulkan"` tries on any version, and does not fall back. Plugins that call OpenGL themselves do not work with Vulkan.
