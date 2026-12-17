#include "TranscriptionModels.h"
#include <juce_cryptography/juce_cryptography.h>

namespace composer::transcription
{
const Model& modelById(const juce::String& id)
{
    for (const auto& model : models)
        if (id == model.id) return model;
    return models[1];
}

juce::File modelFolder()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Application Support/Clef/Models");
}

bool isDownloaded(const Model& model, const juce::File& folder) { return folder.getChildFile(model.file).existsAsFile(); }

juce::Result download(const Model& model, const juce::URL& source, const juce::File& folder, const std::atomic<bool>& cancel,
                      const std::function<void(float)>& progress)
{
    const auto cancelled = juce::Result::fail("The download was cancelled.");
    if (const auto made = folder.createDirectory(); made.failed()) return made;
    const auto target = folder.getChildFile(model.file);
    const juce::TemporaryFile part(target, target.getSiblingFile(juce::String(model.file) + ".part"));
    int status = 0;
    const auto input = source.createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                                                    .withConnectionTimeoutMs(15000).withStatusCode(&status));
    if (input == nullptr || (status != 0 && status != 200))
        return juce::Result::fail("The model could not be downloaded. Check the network connection and try again.");
    const auto total = input->getTotalLength();
    if (total > 0 && folder.getBytesFreeOnVolume() > 0 && folder.getBytesFreeOnVolume() < total + 100 * 1024 * 1024)
        return juce::Result::fail("There is not enough free disk space for this model.");
    {
        juce::FileOutputStream output(part.getFile());
        if (!output.openedOk()) return output.getStatus();
        juce::HeapBlock<char> block(1 << 16);
        juce::int64 written = 0;
        for (;;)
        {
            if (cancel.load()) return cancelled;
            const auto count = input->read(block, 1 << 16);
            if (count <= 0) break;
            if (!output.write(block, static_cast<size_t>(count)))
                return juce::Result::fail("The model could not be written to disk.");
            written += count;
            if (total > 0) progress(static_cast<float>(static_cast<double>(written) / static_cast<double>(total)));
        }
        output.flush();
        if (total > 0 && written != total) return juce::Result::fail("The download stopped before the end. Try again.");
    }
    if (juce::SHA256(part.getFile()).toHexString() != model.sha256)
        return juce::Result::fail("The downloaded file is not the expected model and was discarded.");
    if (cancel.load()) return cancelled;
    if (!part.overwriteTargetFileWithTemporary()) return juce::Result::fail("The model could not be saved.");
    return juce::Result::ok();
}
}
