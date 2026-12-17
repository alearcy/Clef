#pragma once
// D131: the transcription models: what can be downloaded, where it is kept, and the checked download.
// Nothing is downloaded unless a caller asks, after the composer accepted the licence.
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>

namespace composer::transcription
{
struct Model
{
    const char* id;      // stored in the settings
    const char* name;
    const char* size;    // as shown
    const char* file;
    const char* sha256;
};
inline constexpr Model models[] = {
    { "small", "Small", "200 MB", "muscriptor-small-f16.gguf", "925f55af65a20ebc4f8b45ceaf095a12b72493d436cb112623cd0041a1af23d4" },
    { "medium", "Medium", "590 MB", "muscriptor-medium-f16.gguf", "3850cc9e5b436b17a09bd25b8f2615cb3366ab96a71e7b50f73a793a917fdf03" },
    { "large", "Large", "2.6 GB", "muscriptor-large-f16.gguf", "35a750fb1ab1e77195cdc2c0b9b4aeea2f4d59f11f729f02af9920c4854ef72e" } };
inline constexpr const char* modelSource = "https://huggingface.co/DamRsn/muscriptor-gguf/resolve/main/v1/";
inline constexpr const char* licenceName = "CC BY-NC 4.0";
inline constexpr const char* licenceUrl = "https://creativecommons.org/licenses/by-nc/4.0/";

const Model& modelById(const juce::String& id); // medium for an unknown id
juce::File modelFolder();                       // ~/Library/Application Support/Clef/Models
bool isDownloaded(const Model&, const juce::File& folder);

// Downloads to a ".part" file beside the target, checks the hash and only then gives it the model's name: a
// failed, cancelled or wrong download leaves nothing. Any thread but the message thread.
juce::Result download(const Model&, const juce::URL& source, const juce::File& folder, const std::atomic<bool>& cancel,
                      const std::function<void(float)>& progress);
}
