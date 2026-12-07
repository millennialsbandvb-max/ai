#pragma once

#include "../Model/Project.h"

namespace cadence
{

// Knows which plugins exist (VST3 on Windows) and creates instruments and effects.
class PluginHost
{
public:
    PluginHost();
    ~PluginHost();

    juce::AudioPluginFormatManager& getFormatManager() { return formatManager; }
    juce::KnownPluginList& getKnownPlugins()           { return knownPlugins; }
    juce::PropertiesFile* getSettings()                { return appProperties.getUserSettings(); }
    juce::File getDeadMansPedalFile() const;
    void saveKnownPlugins();

    // Creates a processor from a description, or a built-in one ("synth").
    std::unique_ptr<juce::AudioProcessor> create (const juce::String& builtinId,
                                                  const juce::PluginDescription& desc,
                                                  double sampleRate, int blockSize,
                                                  juce::String& error);

    // Rebuilds a track's plugins from the state saved in a project file.
    void restoreTrackPlugins (Track& track, double sampleRate, int blockSize, juce::StringArray& errors);

    static void prepare (juce::AudioProcessor& p, double sampleRate, int blockSize);

private:
    juce::ApplicationProperties appProperties;
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
};

} // namespace cadence
