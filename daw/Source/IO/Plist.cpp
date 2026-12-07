#include "Plist.h"

namespace thinkin::Plist
{

namespace
{
juce::var fromXml (const juce::XmlElement* e)
{
    if (e == nullptr)
        return {};
    const auto tag = e->getTagName();
    if (tag == "dict")
    {
        auto* o = new juce::DynamicObject();
        for (auto* child = e->getFirstChildElement(); child != nullptr; child = child->getNextElement())
        {
            if (child->getTagName() != "key")
                continue;
            auto* value = child->getNextElement();
            o->setProperty (child->getAllSubText(), fromXml (value));
            child = value;
            if (child == nullptr)
                break;
        }
        return juce::var (o);
    }
    if (tag == "array")
    {
        juce::Array<juce::var> arr;
        for (auto* child = e->getFirstChildElement(); child != nullptr; child = child->getNextElement())
            arr.add (fromXml (child));
        return arr;
    }
    if (tag == "string" || tag == "date")  return e->getAllSubText();
    if (tag == "integer")                  return e->getAllSubText().trim().getLargeIntValue();
    if (tag == "real")                     return e->getAllSubText().trim().getDoubleValue();
    if (tag == "true")                     return true;
    if (tag == "false")                    return false;
    if (tag == "data")                     return e->getAllSubText().removeCharacters (" \t\r\n");
    return {};
}

struct BinaryReader
{
    const juce::uint8* d = nullptr;
    size_t size = 0;
    int offsetSize = 0, refSize = 0;
    juce::uint64 numObjects = 0, offsetTable = 0;

    juce::uint64 readBE (size_t pos, int bytes) const
    {
        juce::uint64 v = 0;
        for (int i = 0; i < bytes; ++i)
            v = (v << 8) | (pos + (size_t) i < size ? d[pos + (size_t) i] : 0);
        return v;
    }

    juce::uint64 objectOffset (juce::uint64 index) const
    {
        return readBE ((size_t) (offsetTable + index * (juce::uint64) offsetSize), offsetSize);
    }

    // Reads the length that follows a marker whose low nibble is 0xF.
    juce::uint64 readLength (size_t& pos, int lowNibble) const
    {
        if (lowNibble != 0xF)
            return (juce::uint64) lowNibble;
        const int intMarker = d[pos];
        const int bytes = 1 << (intMarker & 0x0F);
        const auto len = readBE (pos + 1, bytes);
        pos += 1 + (size_t) bytes;
        return len;
    }

    juce::var object (juce::uint64 index, int depth) const
    {
        if (index >= numObjects || depth > 64)
            return {};
        size_t pos = (size_t) objectOffset (index);
        if (pos >= size)
            return {};
        const int marker = d[pos++];
        const int type = marker >> 4, low = marker & 0x0F;
        switch (type)
        {
            case 0x0: return low == 0x9 ? juce::var (true) : (low == 0x8 ? juce::var (false) : juce::var());
            case 0x1: return (juce::int64) readBE (pos, 1 << low);
            case 0x2:
            {
                const auto bits = readBE (pos, 1 << low);
                if (low == 2) { float f; auto b32 = (juce::uint32) bits; std::memcpy (&f, &b32, 4); return (double) f; }
                double v; std::memcpy (&v, &bits, 8); return v;
            }
            case 0x3: { const auto bits = readBE (pos, 8); double v; std::memcpy (&v, &bits, 8); return v; }
            case 0x4:
            {
                const auto len = readLength (pos, low);
                if (pos + len > size) return {};
                return juce::MemoryBlock (d + pos, (size_t) len).toBase64Encoding();
            }
            case 0x5:
            {
                const auto len = readLength (pos, low);
                if (pos + len > size) return {};
                return juce::String::fromUTF8 ((const char*) d + pos, (int) len);
            }
            case 0x6:
            {
                const auto len = readLength (pos, low);
                if (pos + len * 2 > size) return {};
                juce::String s;
                for (juce::uint64 i = 0; i < len; ++i)
                    s += (juce::juce_wchar) readBE (pos + (size_t) i * 2, 2);
                return s;
            }
            case 0x8: return (juce::int64) readBE (pos, low + 1);
            case 0xA:
            {
                const auto len = readLength (pos, low);
                juce::Array<juce::var> arr;
                for (juce::uint64 i = 0; i < len && pos + (i + 1) * (juce::uint64) refSize <= size; ++i)
                    arr.add (object (readBE (pos + (size_t) (i * (juce::uint64) refSize), refSize), depth + 1));
                return arr;
            }
            case 0xD:
            {
                const auto len = readLength (pos, low);
                auto* o = new juce::DynamicObject();
                juce::var result (o);
                for (juce::uint64 i = 0; i < len; ++i)
                {
                    const auto keyRef = readBE (pos + (size_t) (i * (juce::uint64) refSize), refSize);
                    const auto valRef = readBE (pos + (size_t) ((len + i) * (juce::uint64) refSize), refSize);
                    o->setProperty (object (keyRef, depth + 1).toString(), object (valRef, depth + 1));
                }
                return result;
            }
            default: return {};
        }
    }
};
} // namespace

juce::var parse (const juce::MemoryBlock& data)
{
    const auto* bytes = static_cast<const juce::uint8*> (data.getData());
    if (data.getSize() >= 40 && std::memcmp (bytes, "bplist00", 8) == 0)
    {
        BinaryReader r;
        r.d = bytes;
        r.size = data.getSize();
        const size_t trailer = r.size - 32;
        r.offsetSize = bytes[trailer + 6];
        r.refSize = bytes[trailer + 7];
        r.numObjects = r.readBE (trailer + 8, 8);
        const auto top = r.readBE (trailer + 16, 8);
        r.offsetTable = r.readBE (trailer + 24, 8);
        if (r.offsetSize < 1 || r.offsetSize > 8 || r.refSize < 1 || r.refSize > 8 || r.offsetTable >= r.size)
            return {};
        return r.object (top, 0);
    }

    if (auto xml = juce::parseXML (data.toString()))
        if (xml->hasTagName ("plist"))
            return fromXml (xml->getFirstChildElement());
    return {};
}

juce::var parse (const juce::File& file)
{
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data))
        return {};
    return parse (data);
}

} // namespace thinkin::Plist
