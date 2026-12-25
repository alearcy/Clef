# D150: JUCE reads a VST3 plugin's outputs once, when it is created, but Kontakt changes theirs when its state or its
# output configuration changes: names, widths and number. Read again whenever the plugin is activated, or its audio lands
# on the wrong channels. JUCE's sources are never modified: a patched copy of this one header comes first on the include
# path of every target. Include before any target is created.
set(_juce_vst3 "juce_audio_processors_headless/format_types/juce_VST3PluginFormatImpl.h")
set(_juce_overlay "${CMAKE_BINARY_DIR}/ComposerJuce")
file(READ "${JUCE_SOURCE_DIR}/modules/${_juce_vst3}" _vst3)
function(composer_patch_juce before after)
    string(FIND "${_vst3}" "${before}" first)
    string(FIND "${_vst3}" "${before}" last REVERSE)
    if(first EQUAL -1 OR NOT first EQUAL last)
        message(FATAL_ERROR "D150 JUCE anchor missing or ambiguous: ${before}")
    endif()
    string(REPLACE "${before}" "${after}" content "${_vst3}")
    set(_vst3 "${content}" PARENT_SCOPE)
endfunction()
composer_patch_juce("    void prepareToPlay (double newSampleRate, int estimatedSamplesPerBlock) override\n    {"
[[    void prepareToPlay (double newSampleRate, int estimatedSamplesPerBlock) override
    {
        composerPrepare (newSampleRate, estimatedSamplesPerBlock);

        // The new outputs are asked for in turn, and may be settled only by the second activation.
        for (int attempt = 0; attempt < 2 && composerReadOutputs(); ++attempt)
            composerPrepare (newSampleRate, estimatedSamplesPerBlock);
    }

    // Takes the outputs the active plugin has now; false when they are the known ones.
    bool composerReadOutputs()
    {
        const auto now = getBusProperties (holder->component).outputLayouts;
        const auto known = getBusCount (false);

        if (now.isEmpty() || (known < 2 && now.size() < 2))
            return false;

        bool same = now.size() == known, allOn = true;

        for (int i = 0; i < known; ++i)
        {
            const auto* bus = getBus (false, i);
            allOn = allOn && bus->isEnabled();
            same = same && bus->getName() == now.getReference (i).busName
                     && bus->getLastEnabledLayout().size() == now.getReference (i).defaultLayout.size();
        }

        // JUCE has no disabled default layout: leave a plugin that reports an output without channels as it is.
        for (const auto& bus : now)
            same = same || bus.defaultLayout.isDisabled();

        if (same)
            return false;

        const SpinLock::ScopedLockType processLock (processMutex);
        deactivate();
        composerReadingOutputs = true;

        while (getBusCount (false) > 0 && removeBus (false)) {}

        for (const auto& bus : now)
        {
            composerNextOutput = bus;
            composerNextOutput.isActivatedByDefault = allOn || bus.isActivatedByDefault;
            addBus (false);
        }

        composerReadingOutputs = false;
        return true;
    }

    bool canApplyBusCountChange (bool isInput, bool isAdding, BusProperties& properties) override
    {
        if (isInput || ! composerReadingOutputs)
            return false;

        if (isAdding)
            properties = composerNextOutput;

        return true;
    }

    bool composerReadingOutputs = false;
    BusProperties composerNextOutput;

    void composerPrepare (double newSampleRate, int estimatedSamplesPerBlock)
    {]])
composer_patch_juce("    bool canAddBus (bool) const override                                       { return false; }\n    bool canRemoveBus (bool) const override                                    { return false; }"
"    bool canAddBus (bool isInput) const override                               { return ! isInput && composerReadingOutputs; }\n    bool canRemoveBus (bool isInput) const override                            { return ! isInput && composerReadingOutputs; }")
# A block sized before the outputs changed has too few channels for the new ones: that block is silent.
composer_patch_juce("        using namespace Vst;\n        auto numSamples = buffer.getNumSamples();\n"
"        using namespace Vst;\n        auto numSamples = buffer.getNumSamples();\n\n        if (buffer.getNumChannels() < jmax (getTotalNumInputChannels(), getTotalNumOutputChannels()))\n        {\n            buffer.clear();\n            midiMessages.clear();\n            return;\n        }\n")
set(_vst3_previous "")
if(EXISTS "${_juce_overlay}/${_juce_vst3}")
    file(READ "${_juce_overlay}/${_juce_vst3}" _vst3_previous)
endif()
if(NOT _vst3_previous STREQUAL _vst3)
    file(WRITE "${_juce_overlay}/${_juce_vst3}" "${_vst3}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${JUCE_SOURCE_DIR}/modules/${_juce_vst3}")
include_directories(BEFORE "${_juce_overlay}")
