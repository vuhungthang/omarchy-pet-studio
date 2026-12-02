<img src="assets/icon.png" width="64" height="64" alt="">

# Omarchy Pet Studio

A Qt Quick app for importing, making, and showing animated desktop pets on Omarchy. The pet lives on a Hyprland layer above other windows and stays up after you close the studio. Click or tap the pet to wave, or drag it with a mouse or one finger to move it. Imported sheets with look directions react to the pointer while it hovers over the pet.

[![Sprout, the green frog desktop pet, beside the Pet Studio activity tray](preview.png)](https://plugins.omarchy.org/plugin.html?id=io.github.vuhungthang.pet-studio)

## Build and install

On Omarchy, install `base-devel`, `qt6-base`, `qt6-declarative`, `qt6-wayland`, `qt6-imageformats`, `layer-shell-qt`, `libarchive`, and `xdg-desktop-portal` if needed.

```sh
bin/build
build/omarchy-pet-studio
```

Run `bin/install` to build and install the Arch package. Open **Omarchy Pet Studio** from the app launcher. Select a pet in **My pets** to use the animation preview or show it on the desktop. **Ctrl+I** opens import, **Ctrl+N** opens generation, **Ctrl+,** opens preferences, and **Ctrl+Q** closes the studio.

[![Omarchy Pet Studio window with pet library and animation preview](docs/screenshots/studio.png)](docs/screenshots/studio.png)

## Omarchy shell plugin

Clone the repository and run `bin/install-plugin` from the checkout to build and install the companion app and shell plugin for your user. The script installs the CLI, icon, and launcher entry, validates the plugin, and enables **Pet Studio** in the Omarchy bar. Click the paw to show or hide your selected pet, open the studio, or open preferences.

```sh
git clone https://github.com/vuhungthang/omarchy-pet-studio.git
cd omarchy-pet-studio
bin/install-plugin
```

If you install only the bar widget via `omarchy plugin add https://github.com/vuhungthang/omarchy-pet-studio.git --enable`, build and install the companion binary with `bin/install-plugin` (user-local) or `bin/install` (Arch package) so the widget can launch `omarchy-pet-studio`.

The user install uses Bash and `jq` and needs no elevation. The optional Arch package installer uses `makepkg` and can request package manager privileges. The plugin runs in Quattro with user permissions and starts the companion app only when invoked. Model calls and tool permissions belong to the chosen agent CLI. The native import picker requires an XDG desktop portal FileChooser backend.

To update an existing user-local install, run these commands from the checkout after updating it to the revision you want. Restarting both the pet and the activity service loads the new build. Your pet library, selected pet, preferences, and agent connections carry over.

```sh
bin/install-plugin
omarchy-pet-studio stop
omarchy-pet-studio show
```

If you prefer to keep the pet hidden, skip `show`. The next agent hook event can start the activity service again.

The root `manifest.json`, `BarWidget.qml`, and `Panel.qml` follow the [Omarchy plugin development guide](https://plugins.omarchy.org/develop.html). The panel runs within Omarchy’s existing shell. The Qt companion handles the pet overlay, imports, and generation.

```sh
omarchy plugin validate .
omarchy bar move io.github.vuhungthang.pet-studio --section right
omarchy-shell shell summon io.github.vuhungthang.pet-studio '{}'
omarchy-shell shell hide io.github.vuhungthang.pet-studio
omarchy plugin disable io.github.vuhungthang.pet-studio
```

To remove the shell widget, run `omarchy plugin remove io.github.vuhungthang.pet-studio`. A user install leaves the launcher entry and binary available. To remove those too, stop the overlay and remove the installed user files.

```sh
omarchy-pet-studio stop
rm -f -- ~/.local/bin/omarchy-pet-studio \
  "${XDG_DATA_HOME:-$HOME/.local/share}/applications/omarchy-pet-studio.desktop" \
  "${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/256x256/apps/omarchy-pet-studio.png"
```

Use the package manager to remove an Arch package install. Both removal paths preserve your pet library and preferences. If you opted into agent hooks, remove the Pet Studio command entries from Codex's `hooks.json` and the `omarchy-pet-studio-activity` plugin directory from OpenCode's configuration to disconnect them.

Run `bin/test` after building. The test suite also uses Python, Node.js, and `jq`. Run `bin/screenshot-ui` to generate a full UI review gallery in `docs/screenshots/ui-review` using an isolated fixture.

## Desktop pet preferences

Open preferences from the **Preferences** header button, with **Ctrl+,**, or by running `omarchy-pet-studio open --preferences`. The overview shows your current settings. Open a category to make changes, then select **All preferences** to return to the overview. Changes save as you make them.

- [**Pet appearance**](docs/screenshots/pet-appearance.png) controls pet size (default 144 px, with **Reset** when changed), screen position, following the active monitor, hover behavior (**Normal**, **Fade**, or **Dodge**), reduced motion, and automatic hiding during fullscreen windows, screen recording, and screenshot selection. Choose a screen corner and select **Move**, or drag the pet to a custom position. Right-click the desktop pet to hide it.
- [**Notifications**](docs/screenshots/agent-notifications.png) controls when desktop notifications appear, **Respect Omarchy Do Not Disturb**, which events trigger them (including **Outcome unknown**), the pet badge and bubble, sound, and tracking while the pet is hidden.
- [**Agent connections**](docs/screenshots/agent-connections.png) shows the Omarchy default agent, lets you connect supported CLI agents, and controls desktop-app watching for apps like T3 Code.
- [**Generation models**](docs/screenshots/generation-models.png) lets you choose or enter a model per supported agent. **Reset** restores the agent’s default. Changes stay in sync with the **Generate a pet** dialog.
- [**Workflows**](docs/screenshots/workflows.png) covers long terminal command tracking, local model setup and agent quota watching, quiet cues (visual-only reminders and dictation listening cue), and Omarchy hooks (`post-update`, `battery-low`, `theme-set` with per-theme pet pairing).
- To use a global keybinding, bind `omarchy-pet-studio toggle` in Hyprland. The plugin does not assign a key combination. Bind `omarchy-pet-studio focus --next` to jump to the most urgent unread session.

[![Desktop pet preferences overview with five settings categories and live summaries](docs/screenshots/preferences.png)](docs/screenshots/preferences.png)

The [ChatGPT Pets guide](https://learn.chatgpt.com/docs/pets) documents desktop pet selection, show and hide, size and reset, draggable placement, a customizable global shortcut, and OS-level reduced motion. ChatGPT also provides Mini, Quick Chat and a thread activity tray. Pet Studio supports dragging within the current display, corner presets, and a local motion switch, with the bar panel as its desktop control.

## Import a pet

- Local Codex pets under `${CODEX_HOME:-~/.codex}/pets` show up in the Library. Click one to copy it into the studio library.
- In **Import**, select **Choose file…** for a `pet.json`, ZIP, PNG, or WebP, or **Choose folder…** for a `.codex-pet` bundle directory. You can also drop the file or directory onto the preview or enter a path manually.
- For a ChatGPT Work pet, download the transparent PNG or WebP sprite sheet from Library and import the local file. Both the nine-row and eleven-row formats work. A standalone sheet takes its name from the filename.
- Select an animation to preview, then click **Show on desktop**. **Hide pet** stops the overlay.

Imported pets live in `${XDG_DATA_HOME:-~/.local/share}/omarchy-pet-studio/omarchy-pet-studio/pets`. Use the **✕** on a library row to delete an imported pet after confirming. Codex pets in the list are read-only sources, so they have no delete button. An import creates a new copy and leaves the source files intact. The importer follows Orca's [bundle manifest](https://github.com/stablyai/orca/blob/main/src/main/ipc/pets/pet-bundle-manifest-schema.ts) and [Codex frame timing](https://github.com/stablyai/orca/blob/main/src/shared/pets/codex-pet-sprite-defaults.ts). Atlas cells are 192 × 208 pixels in eight columns, with either nine animation rows or nine animation rows plus two look-direction rows.

## Generate a pet

Describe an original pet, optionally attach a reference image (via **Attach image…** or drag-and-drop; use **Change** or **✕** once attached), pick a detected **Agent** and **Model** under **Generation engine**, and click **Generate pet** (or press **Ctrl+Enter**). When a reference image is attached, the text description is optional. Studio checks PATH, common user bin directories, and installed mise tools when the dialog opens, and **↻ Refresh** scans again. Any model you choose or type is saved automatically per agent (with **Reset** to return to the agent’s default), stays synced with **Preferences**, and can also be overridden with `--model` on the CLI. The selected agent needs a configured model and permission to create files in the temporary workspace. Studio stages a zero-dependency pixel-art helper and quality validator (`petkit.py`) into the temporary workspace so every agent can render consistent 48 × 52 pixel art scaled 4× to 1536 × 1872 without installing Python packages. When you attach a reference image (PNG, JPEG, WebP, or GIF), Studio stages a copy inside the temporary workspace and attaches it natively for CLIs that support image flags (Codex, OpenCode, Kilo Code, and Pi) while also referencing it in the prompt for all agents. The studio checks dimensions, transparency, and populated frames before saving the pet. Artwork and motion quality depend on the agent and model. Codex uses workspace-write sandboxing. OpenCode runs with `--auto` and `--archived`. Claude Code receives scoped tool permissions (`Read,Write,Edit,Bash`) with edit approval. Other adapters use their native headless flags and configured tool permissions. Detection confirms that the executable exists. Authentication, model access, and rendering tools are checked by the agent when you run it.

[![Generate a pet dialog with prompt input, reference image drop zone, and inline Agent and Model pickers](docs/screenshots/generate-pet.png)](docs/screenshots/generate-pet.png)

During generation, Studio shows elapsed time, the last observed activity, and when the manifest and sprite sheet appear. Open **View agent output** to inspect recent CLI output. **Hide progress** keeps the job running. Reopen it from **Generation progress** in the header or with **Ctrl+N**.

| During generation | After validation |
| --- | --- |
| [![Generation status with elapsed time and the pet manifest found](docs/screenshots/generation-progress.png)](docs/screenshots/generation-progress.png) | [![Completed generation with both files detected and a Preview pet button](docs/screenshots/generation-complete.png)](docs/screenshots/generation-complete.png) |

Built-in adapters cover Antigravity CLI, Amp, Claude Code, Codex, Crush, Cursor Agent, Devin, Gemini CLI, GitHub Copilot, Grok, Kilo Code, Kimi Code, OpenCode, Pi, and Qwen Code. Run `omarchy-pet-studio agents --json` to inspect your detected options.

For another headless CLI or an executable in a custom location, add an entry to `${XDG_CONFIG_HOME:-~/.config}/omarchy-pet-studio/agents.json` and refresh. A unique `id` identifies the option. Use a command on PATH or an absolute executable path. Include `{prompt}` as its own argument. `{workspace}` expands to the temporary directory in any argument. Optionally add `referenceArgs` with `{reference}` to pass an attached reference image via a CLI flag, and `modelArgs` with `{model}` to enable per-agent model overrides. Studio runs the executable directly.

```json
[
  {
    "id": "my-agent",
    "label": "My Agent",
    "command": "/absolute/path/to/my-agent",
    "args": ["--print", "{prompt}"],
    "referenceArgs": ["--print", "--image", "{reference}", "{prompt}"],
    "modelArgs": ["--model", "{model}"]
  }
]
```

## Agent activity

After installing the studio, open **Preferences → Agent connections** and select **Connect** beside the Omarchy default agent, or select **Connect all** to connect detected, supported CLI agents. The CLI equivalent is `omarchy-pet-studio hooks install --all`. Restart any open Codex session and use `/hooks` to review and trust the Pet Studio hooks. OpenCode discovers the local plugin from its configuration directory. Existing hooks are preserved.

Keep your pet visible while you work. Codex reports submitted turns, approval requests, resumed tool work, completion, and interruptions. OpenCode reports execution start, permission and form requests, completion, errors, and interruptions. Waiting takes priority over other sessions. Completion and failure play once, then the pet returns to the state of any remaining work. Codex’s stop hook does not provide a failure outcome, so an empty stop clears the session. Events reach the pet over the local Unix socket and contain only a session identifier, an activity label and, for Codex, a turn identifier.

You can report your own workflow stages with `omarchy-pet-studio activity SESSION EVENT`. Use a unique session name and one of `working`, `waiting`, `review`, `complete`, `failed`, or `clear`. For example, report `review` while a script runs its checks, then report `complete` on success or `failed` on error. Run `omarchy-pet-studio activity` to inspect the overlay’s current animation and aggregate state.

## Agent notifications

Pet Studio now tracks agent turns the way ChatGPT's desktop pet does. A small background service (`omarchy-pet-studio daemon`) keeps a prioritized activity list, so the pet, the Omarchy bar, native notifications, and the studio all agree on what is running, finished, blocked, or waiting for you.

- **Omarchy-first setup** reads `~/.config/omarchy/defaults/agent` (with `local` mapped to Pi) and shows it in **Preferences → Agent connections**. **Connect** installs the hook for that agent in one click, with a timestamped backup of any files it changes.
- **OpenCode, Codex, and Claude Code** hooks report turn start, approval/input requests, completion, errors, and interruptions. **Antigravity** and **Cursor Agent** are detected automatically through their desktop notifications. OpenCode uses the bundled local plugin; the Claude and Codex installers merge into their normal hook configuration and preserve existing hooks.
- **The pet shows the state** with a color-coded unread badge and a dynamic clickable toast that matches the studio **Activity** tray. Click the toast (marked with a `›` jump cue) to focus the agent, terminal, or URL, or click the badge to open the **Activity** tray (with `WS N` workspace badges, `↗` browser-open indicators, and an **Omarchy DND** status indicator). The badge stays after the toast disappears. See the [live toast](docs/screenshots/short-toast-live/01-toast-visible.png) and the [badge after timeout](docs/screenshots/short-toast-live/03-toast-expired.png).
- **Native Omarchy notifications** use the shell theme and request a four-second timeout for kind-aware statuses (**Needs input**, **Failed**, **Blocked**, **Passed**, **Done**, **Ready**, and **Unknown**). Omarchy shows them for at least five seconds. Expiry leaves the session unread in the activity list. Notifications support click-to-focus, focus suppression in **Only when window is unfocused** mode, and optional sound.
- **Desktop agent apps are read-only**: the service watches the existing `systemd-inhibit` entry for T3 Code's "Agents are working" lock and Omarchy's `~/.local/state/omarchy/notifications/{live,history}.json`. It does not modify T3 Code, Hermes, Orca, Cursor, or any other app.
- **Notifications** supports **Only when window is unfocused**, **Always**, and **Off**, plus **Respect Omarchy Do Not Disturb** (`quiet.json`). The bar widget shows a live status dot and an **Activity** list in its panel.

![Notification settings in Desktop pet preferences](docs/screenshots/agent-notifications.png)

| Desktop pet badge and short toast | Activity tray |
| --- | --- |
| [![Desktop pet with unread badge and clickable failed-job toast](docs/screenshots/pet-notifications.png)](docs/screenshots/pet-notifications.png) | [![Activity tray showing Failed, Unknown, Passed, and Ready workflow rows with workspace chips and Omarchy DND status](docs/screenshots/activity-tray.png)](docs/screenshots/activity-tray.png) |

The activity service records only a session id, agent name, project folder basename, state, short status, and (when available) the window/PID, workspace, branch, and terminal pane used for click-to-focus. It does not collect prompts, transcripts, file contents, or command output. Run `bin/install-agent-hooks` to connect Codex, OpenCode, and Claude Code from the CLI, or use **Connect** in Preferences. The daemon starts automatically on the first hook event or when the pet is shown.

```sh
omarchy-pet-studio hooks status
omarchy-pet-studio hooks install --all
omarchy-pet-studio activity                 # current state, sessions, unread count
omarchy-pet-studio activity deploy complete "Deploy finished"
omarchy-pet-studio focus codex:SESSION       # focus the window and mark it read
omarchy-pet-studio dismiss codex:SESSION
omarchy-pet-studio mute toggle
omarchy-pet-studio stop                     # stop the pet and the activity service
```

## Workflows

Workflow tracking extends the same activity pipeline to work that starts in a terminal and finishes later. The pet earns its place when an outcome makes you want to come back, not on every workspace switch.

- **Builds and tests.** Wrap a command with `omarchy-pet-studio run -- bin/test`, `--label`, `--min-seconds`, `--project`, and `--url`. It reports `running`, then kind-aware **Done**/**Passed** or **Failed**, and exits with the child's exact status. Clicking the toast or badge focuses the terminal window, switches to the stored Tmux pane (`tmux select-pane`) or Herdr pane, and marks the session read.
- **Long commands without wrapping.** `omarchy-pet-studio hooks install shell` writes `pet-studio.bash` and adds a managed, backed-up block to `~/.bashrc`. Interactive commands longer than `PET_STUDIO_MIN_SECONDS` (default 15 seconds) report through `omarchy-pet-studio report`. TUIs and agent CLIs are skipped. `hooks uninstall shell` removes the block.
- **CI.** `omarchy-pet-studio watch-ci --pr 42` or `--run 123456` uses `gh` to watch a run, reports success or failure, and attaches the run URL. Clicking the session opens it in your default browser.
- **Transfers and remote jobs.** `run --remote` (auto-detected for `ssh`, `rsync`, `scp`, `rclone`, `restic`, and `borg`) maps a dropped connection or exit `255` to **Outcome unknown** (displayed as a compact slate **Unknown** badge and toast with `Connection dropped` detail) instead of a false failure. A later `activity SESSION complete` resolves it.
- **Local models and quotas.** The service watches `~/.local/state/omarchy/agent-local/status.json` and `agents/usage/*.json`. It reports model readiness, setup errors, and one deduplicated account near-limit warning per cooldown. Quota sessions open Omarchy's Agents panel.
- **Capture etiquette.** The pet hides automatically during fullscreen windows, `omarchy-screenrecord`, and screenshot selection, then returns. **Preferences → Pet appearance** also covers hover fade or dodge and following the active monitor, while **Preferences → Notifications** covers respecting Omarchy Do Not Disturb.
- **Omarchy hooks and quiet cues.** `hooks install omarchy` adds `post-update`, `battery-low`, and `theme-set` hooks. Theme changes can swap to a paired pet per theme. Reminders produce a visual-only pet cue, and an optional dictation listening cue (a soft radial halo and compact equalizer pill) appears while a configured dictation backend is recording.

[![Workflows preferences covering background work, quiet cues, and Omarchy hooks](docs/screenshots/workflows.png)](docs/screenshots/workflows.png)

| Workflow toast states | Desktop pet states |
| --- | --- |
| [![Toast states for Needs input, Failed job, CI passed, and Outcome unknown](docs/screenshots/workflow-toasts.png)](docs/screenshots/workflow-toasts.png) | [![Desktop pet states for Idle, Working, Waiting, Failed, Unread badge, and Listening](docs/screenshots/pet-states.png)](docs/screenshots/pet-states.png) |

```sh
omarchy-pet-studio run --label tests --min-seconds 5 -- bin/test --unit
omarchy-pet-studio run --remote --label backup -- rsync -a ~/work remote:backup/
omarchy-pet-studio report --label build --duration-ms 42000 --exit 0
omarchy-pet-studio watch-ci --pr 42
omarchy-pet-studio focus --next
omarchy-pet-studio hooks install shell
omarchy-pet-studio hooks install omarchy
omarchy-pet-studio theme set ~/.local/share/omarchy-pet-studio/omarchy-pet-studio/pets/PET_ID
omarchy-pet-studio theme show
omarchy-pet-studio dictation start
```

## CLI

```sh
omarchy-pet-studio open
omarchy-pet-studio open --preferences
omarchy-pet-studio agents --json
omarchy-pet-studio check ./example.codex-pet --json
omarchy-pet-studio import ./example.codex-pet --json
omarchy-pet-studio remove ~/.local/share/omarchy-pet-studio/omarchy-pet-studio/pets/PET_ID
omarchy-pet-studio generate codex "A tiny lavender space cat" --json
omarchy-pet-studio generate opencode "A tiny lavender space cat" --model openai/gpt-6.2-sol --json
omarchy-pet-studio generate codex "Cute pixel art cat" --reference ./my-cat.jpg --json
omarchy-pet-studio generate codex --reference ./my-cat.jpg --json
omarchy-pet-studio overlay ./example.codex-pet
omarchy-pet-studio show
omarchy-pet-studio hide
omarchy-pet-studio state running
omarchy-pet-studio toggle
omarchy-pet-studio wave
omarchy-pet-studio stop
omarchy-pet-studio hooks status --json
omarchy-pet-studio hooks install --all
omarchy-pet-studio hooks install shell
omarchy-pet-studio hooks install omarchy
omarchy-pet-studio hooks uninstall claude
omarchy-pet-studio activity
omarchy-pet-studio activity build waiting "Waiting for approval" --kind job --workspace 3
omarchy-pet-studio run --label tests --min-seconds 5 -- bin/test --unit
omarchy-pet-studio report --label build --duration-ms 42000 --exit 0
omarchy-pet-studio watch-ci --run 123456
omarchy-pet-studio focus codex:SESSION
omarchy-pet-studio focus --next
omarchy-pet-studio dismiss codex:SESSION
omarchy-pet-studio mark-read codex:SESSION
omarchy-pet-studio clear-read
omarchy-pet-studio mute toggle
omarchy-pet-studio dictation toggle
omarchy-pet-studio theme show
```

Run `overlay` in its own terminal or in the background. State names are `idle`, `running-right`, `running-left`, `waving`, `jumping`, `failed`, `waiting`, `running`, and `review`. Agents can set the state by calling the CLI.

## License

[MIT License](LICENSE)
