#include "PluginHost.h"
#include "SynthProcessor.h"

namespace thinkin
{

PluginHost::PluginHost()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "thinkin";
    options.filenameSuffix = "settings";
    options.folderName = "thinkin";
    options.osxLibrarySubFolder = "Application Support";
    appProperties.setStorageParameters (options);

    formatManager.addDefaultFormats();

    if (auto* settings = appProperties.getUserSettings())
        if (auto xml = settings->getXmlValue ("knownPlugins"))
            knownPlugins.recreateFromXml (*xml);
}

PluginHost::~PluginHost()
{
    saveKnownPlugins();
}

juce::File PluginHost::getDeadMansPedalFile() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("thinkin").getChildFile ("PluginScanCrashes.txt");
}

void PluginHost::saveKnownPlugins()
{
    if (auto* settings = appProperties.getUserSettings())
    {
        if (auto xml = knownPlugins.createXml())
            settings->setValue ("knownPlugins", xml.get());
        settings->saveIfNeeded();
    }
}

void PluginHost::prepare (juce::AudioProcessor& p, double sampleRate, int blockSize)
{
    // Ask for stereo in and out where the plugin allows it.
    auto layout = p.getBusesLayout();
    if (layout.outputBuses.size() > 0)
        layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    if (layout.inputBuses.size() > 0)
        layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    if (p.checkBusesLayoutSupported (layout))
        p.setBusesLayout (layout);

    p.setRateAndBufferSizeDetails (sampleRate, blockSize);
    p.prepareToPlay (sampleRate, blockSize);
}

std::unique_ptr<juce::AudioProcessor> PluginHost::create (const juce::String& builtinId,
                                                          const juce::PluginDescription& desc,
                                                          double sampleRate, int blockSize,
                                                          juce::String& error)
{
    std::unique_ptr<juce::AudioProcessor> p;
    if (builtinId == SynthProcessor::builtinId)
        p = std::make_unique<SynthProcessor>();
    else if (builtinId.isEmpty())
        p = formatManager.createPluginInstance (desc, sampleRate, blockSize, error);
    else
        error = "Unknown built-in plugin: " + builtinId;

    if (p != nullptr)
        prepare (*p, sampleRate, blockSize);
    return p;
}

static void restoreSlot (PluginHost& host, PluginSlot& slot, const juce::var& v,
                         double sampleRate, int blockSize, juce::StringArray& errors)
{
    if (! v.isObject())
        return;
    slot.builtinId = v["builtin"].toString();
    if (slot.builtinId.isEmpty())
        if (auto xml = juce::parseXML (v["description"].toString()))
            slot.description.loadFromXml (*xml);

    juce::String error;
    slot.processor = host.create (slot.builtinId, slot.description, sampleRate, blockSize, error);
    if (slot.processor == nullptr)
    {
        errors.add ((slot.description.name.isNotEmpty() ? slot.description.name : slot.builtinId)
                    + ": " + (error.isNotEmpty() ? error : juce::String ("could not be loaded")));
        return;
    }
    juce::MemoryBlock state;
    if (state.fromBase64Encoding (v["state"].toString()) && state.getSize() > 0)
        slot.processor->setStateInformation (state.getData(), (int) state.getSize());
    slot.bypassed = (bool) v["bypassed"];
}

void PluginHost::restoreTrackPlugins (Track& track, double sampleRate, int blockSize, juce::StringArray& errors)
{
    auto& procs = *track.processors;
    const auto& v = track.pluginStateToLoad;
    restoreSlot (*this, procs.instrument, v["instrument"], sampleRate, blockSize, errors);
    if (auto* inserts = v["inserts"].getArray())
        for (int i = 0; i < juce::jmin (inserts->size(), TrackProcessors::numInserts); ++i)
            restoreSlot (*this, procs.inserts[i], inserts->getReference (i), sampleRate, blockSize, errors);

    if (track.type == Track::Type::instrument && procs.instrument.isEmpty())
    {
        juce::String error;
        procs.instrument.builtinId = SynthProcessor::builtinId;
        procs.instrument.processor = create (SynthProcessor::builtinId, {}, sampleRate, blockSize, error);
    }
    track.pluginStateToLoad = juce::var();
}

} // namespace thinkin
