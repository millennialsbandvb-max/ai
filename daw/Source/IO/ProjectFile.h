#pragma once

#include "../Model/Project.h"

namespace thinkin::ProjectFile
{
    constexpr const char* extension = ".thinkin";

    // Saves the project as JSON. Audio files outside the project folder are
    // copied into "<project folder>/Audio Files" when copyAudio is true.
    bool save (Project& project, const juce::File& file, bool copyAudio, juce::String& error);

    // Loads a project. Plugins are not created here: each track's saved plugin
    // state is left in Track::pluginStateToLoad for the engine to restore.
    bool load (Project& project, const juce::File& file, juce::String& error);
}
