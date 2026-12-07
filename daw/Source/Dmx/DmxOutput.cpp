#include "DmxOutput.h"
#include "../Engine/AudioEngine.h"

namespace thinkin
{

DmxOutput::DmxOutput (Project& p, AudioEngine& e) : juce::Thread ("DMX output"), project (p), engine (e)
{
    for (auto& v : live)
        v.store (-1);
    rebuild();
    project.addListener (this);

    if (auto xml = juce::XmlDocument::parse (settingsFile()))
        wantedPort = xml->getStringAttribute ("port");
    if (wantedPort.isNotEmpty())
    {
        juce::String error;
        openPort (wantedPort, error);
    }
    startThread();
}

DmxOutput::~DmxOutput()
{
    project.removeListener (this);
    stopThread (2000);
    std::lock_guard<std::mutex> g (lock);
    port.close();
}

juce::File DmxOutput::settingsFile() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("thinkin").getChildFile ("DMX.xml");
}

void DmxOutput::saveSettings()
{
    juce::XmlElement xml ("DMX");
    xml.setAttribute ("port", wantedPort);
    settingsFile().getParentDirectory().createDirectory();
    xml.writeTo (settingsFile());
}

bool DmxOutput::openPort (const juce::String& name, juce::String& error)
{
    std::lock_guard<std::mutex> g (lock);
    wantedPort = name;
    const bool ok = port.open (name, error);
    status = ok ? "Sending to " + name : error;
    saveSettings();
    return ok;
}

void DmxOutput::closePort()
{
    std::lock_guard<std::mutex> g (lock);
    port.close();
    wantedPort = {};
    status = "Off";
    saveSettings();
}

bool DmxOutput::isOpen() const
{
    std::lock_guard<std::mutex> g (lock);
    return port.isOpen();
}

juce::String DmxOutput::getPortName() const
{
    std::lock_guard<std::mutex> g (lock);
    return wantedPort;
}

juce::String DmxOutput::getStatus() const
{
    std::lock_guard<std::mutex> g (lock);
    return status.isNotEmpty() ? status : juce::String ("Off");
}

void DmxOutput::setLive (int channel, int value)
{
    if (channel >= 1 && channel <= numChannels)
        live[(size_t) channel - 1].store (value < 0 ? -1 : juce::jmin (255, value));
}

int DmxOutput::getLive (int channel) const
{
    return channel >= 1 && channel <= numChannels ? live[(size_t) channel - 1].load() : -1;
}

void DmxOutput::releaseAll()
{
    for (auto& v : live)
        v.store (-1);
}

bool DmxOutput::hasLiveValues() const
{
    for (auto& v : live)
        if (v.load() >= 0)
            return true;
    return false;
}

DmxOutput::Frame DmxOutput::getLastFrame() const
{
    std::lock_guard<std::mutex> g (lock);
    return lastFrame;
}

DmxOutput::Show DmxOutput::makeShow (const Project& p, const juce::String& thruTrackId)
{
    Show s;
    bool anySolo = false;
    for (auto& t : p.tracks)
        anySolo = anySolo || (t->type == Track::Type::dmx && t->solo);
    for (auto& t : p.tracks)
    {
        if (t->type == Track::Type::dmx && t->id == thruTrackId)
            for (auto& [note, g] : t->dmxGroups)
                if (! g.isEmpty())
                    s.thruGroups[note] = g.values;
        if (t->type != Track::Type::dmx || t->mute || (anySolo && ! t->solo))
            continue;
        Show::TrackData td;
        td.universe = t->dmxUniverse;
        for (auto& r : t->regions)
        {
            if (r.kind != Region::Kind::dmx || r.muted || (r.dmxLanes.empty() && r.notes.empty()))
                continue;
            Show::RegionData rd { r.startBeat, r.endBeat(), r.dmxLanes, {} };
            for (auto& n : r.notes)
            {
                auto g = t->dmxGroups.find (n.note);
                if (g == t->dmxGroups.end() || g->second.isEmpty() || n.startBeat >= r.lengthBeats)
                    continue;
                rd.notes.push_back ({ r.startBeat + n.startBeat,
                                      juce::jmin (r.endBeat(), r.startBeat + n.startBeat + n.lengthBeats),
                                      n.velocity, g->second.values });
            }
            td.regions.push_back (std::move (rd));
        }
        s.tracks.push_back (std::move (td));
    }
    return s;
}

void DmxOutput::render (const Show& s, double beat, Frame& out)
{
    out.fill (0);
    auto merge = [&out] (int channel, int value)
    {
        if (channel >= 1 && channel <= numChannels)
        {
            auto& v = out[(size_t) channel - 1];
            v = (juce::uint8) juce::jmax ((int) v, juce::jlimit (0, 255, value));
        }
    };
    for (auto& t : s.tracks)
    {
        if (t.universe != 1)   // one Enttec Pro drives one universe
            continue;
        for (auto& r : t.regions)
        {
            if (beat < r.start || beat >= r.end)
                continue;
            for (auto& lane : r.lanes)
                merge (lane.channel, lane.valueAt (beat - r.start));
            // Notes light their group, scaled by velocity (highest takes precedence).
            for (auto& n : r.notes)
                if (beat >= n.start && beat < n.end)
                    for (auto& [ch, v] : n.values)
                        merge (ch, juce::roundToInt ((float) v * n.velocity));
        }
    }
}

void DmxOutput::renderNotes (const std::map<int, std::vector<std::pair<int, int>>>& groups,
                             const std::map<int, float>& held, Frame& out)
{
    for (auto& [note, velocity] : held)
        if (auto g = groups.find (note); g != groups.end())
            for (auto& [ch, v] : g->second)
                if (ch >= 1 && ch <= numChannels)
                {
                    auto& o = out[(size_t) ch - 1];
                    o = (juce::uint8) juce::jmax ((int) o, juce::roundToInt ((float) v * velocity));
                }
}

void DmxOutput::setPreview (const std::vector<std::pair<int, int>>& values)
{
    std::lock_guard<std::mutex> g (lock);
    preview = values;
}

void DmxOutput::setThruTrack (const juce::String& trackId)
{
    if (thruTrackId == trackId)
        return;
    thruTrackId = trackId;
    engine.setDmxThru (trackId.isNotEmpty());
    rebuild();
}

std::vector<juce::uint8> DmxOutput::enttecPacket (const Frame& f)
{
    constexpr int dataLength = numChannels + 1;   // the start code, then the channels
    std::vector<juce::uint8> p;
    p.reserve (dataLength + 5);
    p.push_back (0x7E);                            // start of message
    p.push_back (6);                               // label: Output Only Send DMX Packet
    p.push_back ((juce::uint8) (dataLength & 0xff));
    p.push_back ((juce::uint8) (dataLength >> 8));
    p.push_back (0);                               // DMX start code
    p.insert (p.end(), f.begin(), f.end());
    p.push_back (0xE7);                            // end of message
    return p;
}

void DmxOutput::rebuild()
{
    auto s = std::make_shared<const Show> (makeShow (project, thruTrackId));
    std::lock_guard<std::mutex> g (lock);
    show = std::move (s);
}

void DmxOutput::run()
{
    while (! threadShouldExit())
    {
        std::shared_ptr<const Show> current;
        {
            std::lock_guard<std::mutex> g (lock);
            current = show;
        }
        Frame frame {};
        if (current != nullptr)
            render (*current, engine.getPositionBeats(), frame);
        // Notes from the keyboard, through the selected DMX track's groups.
        for (auto& n : engine.takeDmxNotes())
        {
            if (n.on && n.velocity > 0.0f) heldNotes[n.note] = n.velocity;
            else                           heldNotes.erase (n.note);
        }
        if (current != nullptr && ! heldNotes.empty())
            renderNotes (current->thruGroups, heldNotes, frame);
        {
            std::lock_guard<std::mutex> g (lock);
            for (auto& [ch, v] : preview)
                if (ch >= 1 && ch <= numChannels)
                    frame[(size_t) ch - 1] = (juce::uint8) juce::jmax ((int) frame[(size_t) ch - 1], v);
        }
        for (size_t i = 0; i < frame.size(); ++i)
            if (const int v = live[i].load(); v >= 0)
                frame[i] = (juce::uint8) v;

        {
            std::lock_guard<std::mutex> g (lock);
            lastFrame = frame;
            if (port.isOpen())
            {
                const auto packet = enttecPacket (frame);
                if (! port.write (packet.data(), packet.size()))
                {
                    port.close();
                    status = wantedPort + " stopped answering (unplugged?). Trying again...";
                }
            }
            else if (wantedPort.isNotEmpty() && juce::Time::getMillisecondCounter() - lastRetry > 2000)
            {
                // Plugged back in: pick it up again without a trip to Settings.
                lastRetry = juce::Time::getMillisecondCounter();
                juce::String error;
                if (port.open (wantedPort, error))
                    status = "Sending to " + wantedPort;
            }
        }
        wait (25);
    }
}

} // namespace thinkin
