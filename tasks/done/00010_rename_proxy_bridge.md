# Rename HeddleProxy / HeddleBridge to intuitive names

**Status:** DONE (2026-12-08) — user picked Rack+Link. Renamed across:
juce_add_plugin PRODUCT_NAME/NAME/BUNDLE_ID (com.heddle.rack / com.heddle.link),
bundle outputs (HeddleRack.vst3 / HeddleLink.vst3), getName() + editor title +
RUN-banner tokens (plugin=HeddleRack / plugin=HeddleLink), MSI directories +
Source paths, loader discovery (CURRENT name first, LEGACY name fallback —
old bundles keep working), staging scripts, bat (%~dp0), both READMEs (+
rename map). Deliberately KEPT legacy: field-log dirs (~\HeddleProxy\,
~\HeddleBridge\), ring names (heddle.bridge.in/out), heddle-proxy.exe tool,
bridge kAppName (doubles as settings-dir name). Version 0.1.16.
**Target version:** 0.1.15+
**Description:** User: "if you have bridge VST and proxy VST, it's always very difficult
to intuitively say correctly which is what." Proposed pairs (my pick first):
1. **HeddleRack** (the chain-hosting main plugin) + **HeddleLink** (device/OSC side)
2. HeddleCore + HeddleRelay
3. HeddleHost + HeddleRemote
Ripple if renamed: VST3 bundle ids/NSUUIDs, registry keys, loader discovery strings,
run-loader-test.bat, docs, field-log grep patterns (user's 000_debug.log tokens),
MSI component names. Do it AFTER the single-MSI restructure (00006) to avoid double
churn; renaming also touches old-log readability — keep a rename map in README.
**References:** user audio 2026-12-08.
**Next steps:** user picks names → rename across code+packaging → silent-cycle retest.
