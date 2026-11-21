# Code Together for Unreal Engine

![Code Together for Unreal Engine](docs/images/banner.webp)

An editor-only plugin for Unreal Engine 5.7. The current development build includes viewport drawing and shares the local display name and favorite color with the Unity and Godot adapters on Windows. Session integration is in development.

## Install from source

1. Generate Visual Studio project files from `CodeTogetherHost.uproject`, then build `CodeTogetherHost` using **Development Editor | Win64**.
2. Open `CodeTogetherHost.uproject` and choose **Tools > Code Together**.
3. To use the plugin in another project, copy `Plugins/CodeTogether` into that project's `Plugins` directory, then build and reopen the project.

Open **Drawing Tools** in the Level Viewport for guides. Right-click or press Escape to cancel an active placement. Open **Misc > Drawing** for placement and eraser settings.

Run `Automation RunTests CodeTogether.Profile` in the Unreal Output Log to check shared profile persistence.

[Code Together overview](https://github.com/KD-Kevin/code-together) · [Shared Perspective](https://github.com/KD-Kevin/Shared-Perspective)
