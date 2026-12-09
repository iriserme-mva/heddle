# 00016 — Multi-rack unique hosts + AUTO-START + restart-surviving identity (0.1.18)

Spec (user, 2026-12-09, verbatim fragments):
- "Let's ensure I can run multiple racks, and each automatically gets a unique host, with Auto start if enabled, not only Auto stop"
- "And they should both ensure they survive restart ( so parameters such as port or name or id for named IPC should be preserved and forwarded to host upon startup in eg coding"
- "Adjust names so bundle and target aligns"

## Design
- **Unique host per rack**: each HeddleRack instance spawns its own hidden
  heddle-host with a fresh random ring prefix (`heddle.%08x`), a per-instance
  config (`Documents\Heddle\chain-<prefix>.json`) and an ephemeral OSC port
  (`--osc-port 0`). Host publishes `<port>,<pid>` in
  `HKCU\Software\Heddle\Hosts\<prefix>` on bind; removes it on clean exit.
- **Handshake**: AUTO-START path is non-blocking (timer polls the registry at
  1 Hz, 15 s cap) so the shared JUCE message thread never freezes; manual
  "Start host" keeps a short blocking poll (user-initiated).
- **AUTO-START HOST** checkbox (settings `autoStartHost`, beside `autoCloseHost`):
  the first PREPARED tick resolves identity — re-attach to a surviving host
  (registry entry + live pid) or launch fresh when enabled. Probes/type-checks
  never prepare → never launch. Enabling with no host owned starts one at once.
- **Restart survival**: identity `{prefix, port}` persisted in VST3 state
  (saved with the project). On reopen: registry + pid liveness → re-attach to
  the same rings with the registry's LIVE port; dead host + AUTO-START → fresh
  launch forwarding the identity on the command line. Stale entries dropped
  by pid check. Re-attach grace watch: rings not up within ~10 ticks and
  AUTO-START on → re-resolve (launch). `sendVstDownOsc` guards `port<=0`.
- **Name alignment**: dirs/targets/files renamed so bundle == target == dir
  (see STATUS entry); CMake targets `heddle_rack_plugin` /
  `heddle_control_plugin`; ci.yml + packaging scripts + docs refs updated.

## Implementation (commit 84cbb2c)
- `host/src/host_main.cpp`: `writeHostRegistry`/`removeHostRegistry`,
  `oscPortExplicit` (`--osc-port 0`), publish in `setupOsc`, cleanup in `stopAll`.
- `host/heddle_rack/rack_plugin.cpp`: `LaunchResult`/`launchChainHost`
  (shared launcher, `waitForPort` flag), `registryHostEntry`/`hostPrefixAlive`/
  `removeRegistryEntry`, `resolveIdentity`/`launchNewHost` (out-of-line, need
  BridgeSettings), state-blob getState/setStateInformation, handshake members
  (`hsActive_`/`hsPrefix_`/`hsDeadlineMs_`), editor AUTO-START button,
  `setIdentity`/`hostLaunched`/`setAutoCloseFlag`, onStart via shared launcher.
- Version 0.1.18: root CMake, both plugin CMakeLists, `kBuildTag`,
  `kBuildRevision` (control), MSI Version + InstalledVersion.

## Verification
- Live matrix (loader ×2, each Control+Rack, autoStart=1/autoClose=1):
  two hosts, unique prefixes (`4240fdc4`/`720e553d`) + unique ports (handshake
  <1 s warm); graceful quit #1 → only its host closed (auto=1) and removed
  its registry entry; #2's host untouched; teardown left the table clean.
- Gates: build RC=0 (new target names), ctest 100%, dark 0 errors,
  preserve 30/30, 7z entry extensionless (Gmail-safe).
- Cold-exe quirk: first spawn after relink can stall CreateProcessW ~26 s
  (Defender scan; twin-spawn observed only on cold runs; survivor always
  correct). Environmental, not code.
- NOT locally testable: restart re-attach (needs DAW project save/load) —
  code-verified; user field test requested via ship email.

## Ship
MSI 27,107,328 B sha `3cfdb4a5538c…`; 7z 20,256,592 B sha `9d0766117b7a…`;
emailed with probe→IMAP→Sent verification (send_0118_ship.py).