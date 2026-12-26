# OpenUaSim

[![Build and Test](https://github.com/sanny32/OpenUaSim/actions/workflows/build-test.yml/badge.svg)](https://github.com/sanny32/OpenUaSim/actions/workflows/build-test.yml)
[![Latest release](https://img.shields.io/github/v/release/sanny32/OpenUaSim)](https://github.com/sanny32/OpenUaSim/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

OpenUaSim is an open source OPC UA simulation server with a desktop UI, built on
Qt 6 and [QUaServer](https://github.com/sanny32/QUaServer).

![OpenUaSim light theme](.github/assets/app-light.png)
*A server overview in the light theme*

![OpenUaSim dark theme](.github/assets/app-dark.png)
*A server objects in the dark theme*

## Features

- Custom address spaces with folders, objects and typed scalar or array
  variables, configurable access levels, initial values and Good, Bad or
  Uncertain quality for testing client behavior.
- Variable simulation with sine, square, triangle, ramp, random and step
  waveforms, Boolean toggles, counters and value lists, with configurable timing,
  amplitude and offset.
- Callable OPC UA methods to reset variables or set their values, and configurable
  method scenarios with typed arguments, output sources and ordered variable assignments.
- Numeric limit alarms and Boolean off-normal alarms, with event notifications and
  client acknowledgement.
- In-memory value history accessible through `HistoryRead`, with configurable
  retention by value count and age.
- NodeSet2 companion model import, namespace export and instantiation of imported
  object types and standard variable types. Supported variables in imported
  models can use simulation, alarms and history.
- Variable icons published to clients as the standard `Icon` property (32×32
  PNG, `ImagePNG`).
- `opc.tcp` endpoints with configurable security policies and message security
  modes, anonymous access, username/password and X.509 user certificate
  authentication, certificate trust validation and a configurable session limit.
- Local Discovery Server (LDS) registration with automatic renewal, allowing
  clients to find the server through `FindServers`.

### Limitations

All enabled endpoints share one TCP port.
Method scenarios currently support `SET` actions. Delayed `WAIT` actions are not supported.
Simulation sources produce scalar values.

### Method scenarios

Create a **Method** with the **Scenario** action under a folder or object, then
select it to add input and output arguments. Enter a built-in data type such as
`Double` or `UInt32[]` for an array. Imported methods keep the signature defined
by their model and offer the same source and action editors.

For each output, double-click its **Source** cell and choose a constant, an input
argument, a variable or a simulation. Constants use semicolons between array
elements; an empty constant uses the type's default value. Input and variable
sources must match the target's underlying data type and scalar or array shape.

Use **Add SET** to assign a variable when the method is called. Enter its NodeId,
double-click its **Source** cell, and use **Up**, **Down** or **Enabled** to control execution.
Enabled assignments run in order, then output values are sampled. For example,
a method can copy its first input into a setpoint variable and return that
variable's updated value. A configured Bad response status performs no assignments.
An unavailable source or target returns `BadConfigurationError`; already completed
assignments are retained if a later runtime error occurs.

### JavaScript

Start the sample server, open **Server → Scripts**, click **New**, keep **Manual**
and select **Enabled**. Enter this function body to toggle the tank inlet.

```js
const valve = "ns=1;s=Tank_01.InletValve";
ua.write(valve, !ua.read(valve));
log.info("Inlet open = " + ua.read(valve));
```

Use **Check syntax**, review all scripts, then allow execution for this session,
click **Apply** and **Run**. Use **Ctrl+Space** for API completion. Import and export
use UTF-8 JavaScript files. Saving a project embeds the source in format 4.
Opening a project or applying script edits clears the previous permission.

Only run trusted projects. Scripts run in the application process with a 100 ms
interrupt timer and no separate memory limit. Periodic scripts run on workers
with a minimum interval of 10 ms. Busy ticks are skipped and an execution error
stops that timer until reactivation. Other events run synchronously.

- Use `ua.exists(id)`, `ua.read(id)` and `ua.write(id, value)` with managed scalar
  variables. Use `ns=1;` for project nodes and `nsu=` for imported models.
  Int64 and UInt64 reads use decimal strings. DateTime uses ISO 8601.
  A script sees its own pending writes. Avoid driving the same target from
  multiple scripts or a waveform generator.
- **Client write** and **Value change** receive `nodeId`, `value` and `oldValue`.
  Script writes do not trigger further write or change handlers.
- **Server start** and **Server stop** run at the corresponding transitions.
  Grant permission before starting to receive the start event.
- `dt` and `elapsed` count seconds since the last dispatch and activation.
  Use `state.get(key)` and `state.set(key, value)` for JSON data local to each
  script until deactivation. Use `log.info`, `log.warn` and `log.error` for diagnostics.
- **Method call** overrides a project scenario or configurable imported method.
  Read `inputs` and return e.g. `{status: "Good", outputs: [inputs[0] * 2]}`
  for a method with one numeric input and one scalar output. A Bad status
  such as `"BadOutOfRange"` discards pending writes.

## Quick start

On first launch OpenUaSim opens a sample project: a `FactoryLine_01` folder with
a motor, a conveyor, a pump and a tank, each holding simulated variables.
The sample includes endpoints with and without message security; the steps below
use the unsecured endpoint with anonymous access.

1. Choose **Server → Start Server**.
2. Connect any OPC UA client — for example
   [OpenUaExplorer](https://github.com/sanny32/OpenUaExplorer) — to
   `opc.tcp://localhost:48400` with security `None` and anonymous login.
3. Browse `Objects/FactoryLine_01` and subscribe to a variable to watch it change.

## System requirements

The application runs on:

- <img src="docs/icons/logo_windows.svg" width="16" height="16" /> **Windows** 10 or later (x64)
- <img src="docs/icons/logo_apple.svg" width="16" height="16" /> **macOS** 13 or later (Apple silicon)
- <img src="docs/icons/logo_linux.svg" width="16" height="16" /> **Linux** — x86-64, glibc 2.28 or newer

Linux binaries require compatible Qt and OpenSSL libraries. Compatibility with
glibc 2.28 requires a build using a compatible toolchain and dependencies; see
[BUILDING.md](BUILDING.md#linux).

## Building

Requirements:

- **CMake** 3.22 or newer and a **C++17** compiler.
- **Qt** 6.9 or newer (Core, Gui, Network, Widgets, Svg; Test for the test suite).
- **Qt LinguistTools** for the application translations.
- **Git** and **Python 3** — QUaServer and open62541 are fetched and built
  during configuration.
- **OpenSSL 3** for encryption (on by default). On Windows the OpenSSL from the Qt
  installer is found automatically.

The build is continuously tested on:

- **Ubuntu Linux** (latest GitHub runner)
- **Windows** (latest GitHub runner, MSVC)
- **macOS** (latest GitHub runner, Apple silicon)

The helper scripts prepare the dependencies and build a Release version with Ninja:

```powershell
# Windows (PowerShell)
.\build.ps1
.\build.ps1 -Tests
.\build.ps1 -InstallPrefix "D:\Apps\OpenUaSim"
```

```sh
# Linux and macOS (Bash)
bash build.sh
bash build.sh --tests
bash build.sh --install="$HOME/.local"
```

Use `-Help` or `--help` for options. See [BUILDING.md](BUILDING.md) for dependency
installation, build directories and installation details.

Alternatively, configure, build and run the tests with CMake, pointing
`CMAKE_PREFIX_PATH` at your Qt kit. Omit `-DOUASIM_BUILD_TESTS=ON` to build without
tests.

```sh
cmake -S src -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/6.9/<kit> -DOUASIM_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Options:

| Option                   | Default  | Description                                 |
|--------------------------|----------|---------------------------------------------|
| `OUASIM_BUILD_TESTS`     | `OFF`    | Build the Qt Test suites (needs Qt Test).   |
| `OUASIM_WITH_ENCRYPTION` | `ON`     | Build QUaServer with OpenSSL 3 encryption.  |
| `OUASIM_DEPLOY_RUNTIME`  | `ON`     | Deploy Qt/OpenSSL on Windows/macOS install. |
| `OUASIM_QUASERVER_TAG`   | `master` | QUaServer git tag or commit to fetch.       |

## Feedback

Found a bug or missing a feature? Open an issue in the
[issue tracker](https://github.com/sanny32/OpenUaSim/issues).
Pull requests are welcome.

## MIT License

Copyright 2026 Alexandr Ananev [mail@ananev.org]

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
