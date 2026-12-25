// D146: Demucs behind the separation boundary. The only file that joins its runtime to Clef.
#include "DemucsRuntime.h"
#include "StemSeparation.h"
#include <stdexcept>

namespace composer::stems
{
namespace
{
class DemucsBackend final : public Backend
{
public:
    void load() override
    {
        const auto model = demucsModelFolder().getChildFile(demucs::modelFile);
        if (!model.existsAsFile()) throw std::runtime_error(("The separation model is missing from " + model.getParentDirectory().getFullPathName() + ".").toStdString());
        // A cache of its own: Core ML's compiled copy is not renewed when a later export has the same name.
        const auto cache = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Caches/Clef/CoreML/demucs-4.1.0");
        cache.createDirectory();
        runtime = std::make_unique<demucs::Runtime>(model.getFullPathName().toStdString(), juce::jlimit(1, 4, juce::SystemStats::getNumCpus() - 2),
                                                    cache.getFullPathName().toStdString());
    }
    void separate(const std::vector<float>& mix, std::vector<float>& stems) override { runtime->run(mix, stems); }

private:
    std::unique_ptr<demucs::Runtime> runtime;
};
}

std::unique_ptr<Backend> makeDemucsBackend() { return std::make_unique<DemucsBackend>(); }

juce::File demucsModelFolder()
{
    if (const auto custom = juce::SystemStats::getEnvironmentVariable("CLEF_DEMUCS_MODELS", {}); custom.isNotEmpty())
        return juce::File(custom);
    return juce::File::getSpecialLocation(juce::File::currentApplicationFile).getChildFile("Contents/Resources/Demucs");
}
}
