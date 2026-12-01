# Code Together for Unreal Engine

![Code Together for Unreal Engine](docs/images/banner.webp)

An editor-only plugin for Unreal Engine 5.7. The Windows adapter shares the local profile and Shared Perspective session with companion adapters such as Unity.

## Install from source

1. Generate Visual Studio project files from `CodeTogetherHost.uproject`, then build `CodeTogetherHost` using **Development Editor | Win64**.
2. Open `CodeTogetherHost.uproject` and choose **Tools > Code Together**.
3. To use the plugin in another project, copy `Plugins/CodeTogether` into that project's `Plugins` directory, then build and reopen the project.

Unreal looks for Shared Perspective in the shared profile, `SHARED_PERSPECTIVE_HOME`, and parent folders. If it is missing, use **Locate Shared Perspective** on **Connection** to select the checkout with its Node dependencies installed. Use **Join Current Session** when another adapter on this computer has joined a session, **Local Servers** to join a running local host, or **Join by Address** for an endpoint. **Host a Session** starts a hosted server. Standalone servers are launched through the Shared Perspective terminal or batch scripts. Favorites and recent connections show availability and offer **Rehost** when a compatible adapter saved local host settings. An Unreal-hosted session runs while its hosting editor is open.

**Session** shows participants and their connected apps, session colors, and moderation. Click your own participant row to change your session color. The same picker appears in **User** after joining, alongside your shared favorite color. You can edit the session name, password, and user limit when the host runs on this computer and provides a compatible settings service. **Chat** sends messages to the connected adapters.

In an Unreal-hosted session, open the same saved map on both editors. Under **Session → Scene**, **Active** publishes edits while working, **Discrete** publishes on save or when the authority chooses **Sync Scene**, **On Join** catches up when opening the map, and **Off** pauses scene syncing. **Review Scene Overrides** enables review before applying. Actor removals and updates that would override unsaved local edits also require review. Scene sync covers transforms, labels, and hidden-in-game flags of existing unattached actors in the persistent level, plus static mesh replacement, creation, and removal for plain static mesh actors with shared assets. Applying a revision is one Unreal undo step.

**Misc → Scene Presence** controls the viewport robots, including position and rotation lerp and the inactivity delay. The robots display teammates' editor camera poses on the same saved map. Unreal uses the shared robot geometry with baked surface colors, participant tint, and a viewport outline.

Open **Drawing Tools** in the Level Viewport for guides. Right-click or press Escape to cancel an active placement. Use **Ctrl+Z** and **Ctrl+Y** for placement, deletion, and eraser edits. Each eraser drag is one undo step. In an Unreal-hosted session, guide edits and undo/redo are shared with Unreal editors that open the same saved map. The host uses the map's persistent package ID and retains completed guides for editors that join later. Open **Misc > Drawing** for placement and eraser settings.

**Misc > Drawing** shares the placement plane, Follow Surfaces, snap distance, line width, pencil minimum segment length, smoothing, and pencil grid snap with the Unity adapter. Fixed height and collision channels are local to Unreal. The viewport toolbar wraps in narrow viewports and includes **Delete All Mine** for the current level.

Middle-click a point in the viewport to place a context ping. In an Unreal-hosted session, Unreal teammates viewing the same saved map see the marker in your session color. **Misc > Context Ping** shares the binding, modifier, duration, size, and reduced-motion preferences with Unity.

**Misc → Audio** uses the shared Join, Disconnect, and Ping sounds. Each event has its own clip, volume, and Preview button. The selected clips and volumes are shared with Unity.

Under **AI → AI Workspace**, use **Copy Setup Request for Work** for guided setup, or use **Manual Setup** to start or attach a Code Together connector. Local workspaces can add several agents and set each to **Off** or **On Request**. API chat providers are ChatGPT, Claude, Gemini, and Grok. Coding providers are Codex and Claude Code. Ollama and compatible chat endpoints are also available. For step-by-step setup, expand **Manual Setup Guide** at the bottom of the AI tab.

In a Unity- or Unreal-hosted session, **Share Workspace with Session** makes the host workspace available to joined adapters that support shared agents. The host controls the agents and keeps provider keys local. To copy saved Unity profiles into a separate Unreal workspace on the same PC, start the local workspace and use **AI > Manual Setup > Import Saved Unity Agents**. Import keeps existing Unreal agents and copies agent settings. The Unreal connector uses its own credentials and conversation history.

Use **Preferred Objects** to add a selected Level Editor actor or enter an Unreal asset or content folder path. Unreal includes these references in requests sent through its local workspace.

Run `Automation RunTests CodeTogether` in the Unreal Output Log to check drawing geometry, undo and redo, endpoint parsing, profile persistence, and shared preferences.

In PowerShell, set `$env:CODE_TOGETHER_TEST_RUNTIME` to the Shared Perspective `server` directory, then run `node --test Tests/SharedPerspective.test.cjs` from the Unreal repo to test the coordinator integration with an isolated profile.

[Code Together overview](https://github.com/KD-Kevin/code-together) · [Shared Perspective](https://github.com/KD-Kevin/Shared-Perspective)
