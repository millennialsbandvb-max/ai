#pragma once

#include <juce_core/juce_core.h>

namespace thinkin
{

// A plain write-only serial port (COM port on Windows, /dev/tty* elsewhere).
// The Enttec DMX USB Pro shows up as one through the FTDI driver.
class SerialPort
{
public:
    struct Info
    {
        juce::String name;          // "COM5" or "/dev/ttyUSB0": what open() takes
        juce::String description;   // "COM5 (USB Serial Port - FTDI)"
    };
    static std::vector<Info> list();

    SerialPort() = default;
    ~SerialPort() { close(); }

    bool open (const juce::String& name, juce::String& error);
    void close();
    bool isOpen() const;
    bool write (const void* data, size_t size);
    const juce::String& getName() const { return name; }

private:
    juce::String name;
   #if JUCE_WINDOWS
    void* handle = nullptr;
   #else
    int fd = -1;
   #endif

    JUCE_DECLARE_NON_COPYABLE (SerialPort)
};

} // namespace thinkin
