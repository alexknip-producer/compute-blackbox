# CHURCH ORGAN VST3

Native Windows x64 audio effect for guitar DI. Use a 48 kHz session and add
CHURCH ORGAN as an insert on the audio track. The plug-in accepts mono and
stereo input, reports zero samples of latency, and uses the host's parameter
editor. Its five stepped controls come from the LLFX manifest. Bypass retains
the dry input at unity gain. The plug-in rejects sample rates other than 48 kHz.

Copy the entire `CHURCH ORGAN.vst3` folder to
`C:\Program Files\Common Files\VST3\` and restart or rescan the host.

## Build on Windows

Use CMake 3.25+, Visual Studio 2022 and the ClangCL toolset. The plug-in compiles
`modules/pedal-effects/church-organ.c` directly. Get the SDK with its submodules.

```powershell
git clone --branch v3.8.0_build_66 --recurse-submodules https://github.com/steinbergmedia/vst3sdk.git sdk-vst3
cmake -S ports/church-organ-vst3 -B organ-build -G 'Visual Studio 17 2022' -A x64 -T ClangCL -DVST3_SDK_ROOT="$PWD/sdk-vst3"
cmake --build organ-build --config Release --target church_organ church_organ_validate
```

The bundle is in `organ-build/VST3/Release`. The branch workflow builds and runs
Steinberg Validator twice. The stock validator starts processing tests at
44.1 kHz. A second run sets the validator's test defaults to 48 kHz and retains
its multi-rate probe so that unsupported rates can still be checked.
