# HeddleInstrument VST3 (0.1.17 rename: was HeddleLink, before that HeddleBridge) -- the DAW-facing half of the t5 bridge.
#
# Routes DAW audio to/from a running heddle-host over named shared-memory rings
# (heddle::AudioRing, from heddle_core). Built in CI as a compile + instantiation
# check (the heddle-bridge-test round-trip drives the rings directly; it does
# not load this plugin).
#
# NOTE: juce_add_modules() is called by JUCE's top-level CMakeLists (via
# FetchContent at the host level) -- do NOT call it again here.

juce_add_plugin(heddle_instrument_plugin
    FORMATS VST3
    PRODUCT_NAME "HeddleInstrument"
    NAME "HeddleInstrument"
    MANUFACTURER "Heddle"
    COMPANY_NAME "Heddle"
    COMPANY_WEBSITE "https://github.com/iriserme-mva/heddle"
    COMPANY_COPYRIGHT "Copyright (c) 2026 Heddle"
    BUNDLE_ID "com.heddle.instrument"
    PLUGIN_CODE "HdIn"
    VERSION "0.1.46"
    # Same crash as the smoke plugin (juce_vst3_helper 0xC0000005/SIGSEGV on
    # CI with JUCE 8.0.4). HeddleInstrument is a manual/DAW plugin, so moduleinfo
    # scanning is not required.
    VST3_AUTO_MANIFEST FALSE)

target_sources(heddle_instrument_plugin PRIVATE instrument_plugin.cpp)
target_link_libraries(heddle_instrument_plugin
    PRIVATE
        heddle_core
        juce::juce_audio_processors
        juce::juce_graphics
        juce::juce_gui_basics)

# The launcher editor needs the GUI stack (juce_gui_basics). The core AudioRing
# API needs only heddle_core. No audio devices and -- critically -- no
# juce_audio_plugin_client (the plugin target already compiles the VST3 SDK
# base; a second copy would ODR-conflict. Same rule as every host target).

# The editor uses synchronous FileChooser::showDialog / AlertWindow modal
# loops (the launcher runs on the host message thread, so a nested dispatch
# loop is the right model there -- JUCE only compiles those APIs under this
# define to force DAW-embedded plugins to think about it explicitly).
target_compile_definitions(heddle_instrument_plugin PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)

# Headless CI: disable the web browser so the juce_gui_extra sources
# (compiled into this target via the gui modules) don't drag in GTK (Linux)
# or WebKit (macOS).
target_compile_definitions(heddle_instrument_plugin PRIVATE JUCE_WEB_BROWSER=0)

# No networking: JUCE_USE_CURL defaults to 1 and #includes <curl/curl.h> on
# Linux/BSD, where CI runners lack libcurl dev headers.
target_compile_definitions(heddle_instrument_plugin PRIVATE JUCE_USE_CURL=0)

# Must come AFTER juce_add_plugin: it writes into the target's generated
# sources dir. Produces JuceHeader.h (module includes + JucePlugin_CreateInstance).
juce_generate_juce_header(heddle_instrument_plugin)
