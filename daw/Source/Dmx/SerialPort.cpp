#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#else
 #include <fcntl.h>
 #include <termios.h>
 #include <unistd.h>
#endif

#include "SerialPort.h"

namespace thinkin
{

#if JUCE_WINDOWS

std::vector<SerialPort::Info> SerialPort::list()
{
    // Every COM port Windows knows about, from the registry. FTDI ports
    // (the Enttec Pro uses one) are listed as \Device\VCP0, \Device\VCP1...
    std::vector<Info> ports;
    HKEY key = nullptr;
    if (RegOpenKeyExW (HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &key) != ERROR_SUCCESS)
        return ports;
    for (DWORD i = 0;; ++i)
    {
        wchar_t valueName[256] = {};
        wchar_t data[256] = {};
        DWORD nameLen = 255, dataLen = sizeof (data) - sizeof (wchar_t), type = 0;
        if (RegEnumValueW (key, i, valueName, &nameLen, nullptr, &type, reinterpret_cast<LPBYTE> (data), &dataLen) != ERROR_SUCCESS)
            break;
        if (type != REG_SZ)
            continue;
        const juce::String port (data), device (valueName);
        juce::String kind = device.containsIgnoreCase ("VCP") ? "USB serial - FTDI (Enttec)"
                          : device.containsIgnoreCase ("USBSER") ? "USB serial"
                          : device.fromLastOccurrenceOf ("\\", false, false);
        ports.push_back ({ port, port + " (" + kind + ")" });
    }
    RegCloseKey (key);
    std::sort (ports.begin(), ports.end(), [] (const Info& a, const Info& b)
               { return a.name.substring (3).getIntValue() < b.name.substring (3).getIntValue(); });
    return ports;
}

bool SerialPort::open (const juce::String& portName, juce::String& error)
{
    close();
    const auto path = "\\\\.\\" + portName;
    HANDLE h = CreateFileW (path.toWideCharPointer(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
        const auto code = GetLastError();
        error = "Could not open " + portName + (code == ERROR_ACCESS_DENIED ? ": another program is using it."
                                              : code == ERROR_FILE_NOT_FOUND ? ": it is not plugged in."
                                              : " (error " + juce::String ((int) code) + ").");
        return false;
    }
    // The Enttec Pro ignores these, but a sane setting keeps other drivers happy.
    DCB dcb {};
    dcb.DCBlength = sizeof (dcb);
    if (GetCommState (h, &dcb))
    {
        dcb.BaudRate = 57600;
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        dcb.fBinary = TRUE;
        dcb.fOutxCtsFlow = FALSE;
        dcb.fRtsControl = RTS_CONTROL_ENABLE;
        dcb.fDtrControl = DTR_CONTROL_ENABLE;
        SetCommState (h, &dcb);
    }
    COMMTIMEOUTS timeouts {};
    timeouts.WriteTotalTimeoutConstant = 500;
    timeouts.ReadIntervalTimeout = MAXDWORD;
    SetCommTimeouts (h, &timeouts);
    handle = h;
    name = portName;
    return true;
}

void SerialPort::close()
{
    if (handle != nullptr)
        CloseHandle ((HANDLE) handle);
    handle = nullptr;
    name = {};
}

bool SerialPort::isOpen() const { return handle != nullptr; }

bool SerialPort::write (const void* data, size_t size)
{
    if (handle == nullptr)
        return false;
    DWORD written = 0;
    return WriteFile ((HANDLE) handle, data, (DWORD) size, &written, nullptr) && written == size;
}

#else

std::vector<SerialPort::Info> SerialPort::list()
{
    std::vector<Info> ports;
    for (auto pattern : { "ttyUSB*", "ttyACM*", "cu.usbserial*", "cu.usbmodem*" })
        for (auto& f : juce::File ("/dev").findChildFiles (juce::File::findFiles, false, pattern))
            ports.push_back ({ f.getFullPathName(), f.getFullPathName() });
    return ports;
}

bool SerialPort::open (const juce::String& portName, juce::String& error)
{
    close();
    const int f = ::open (portName.toRawUTF8(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (f < 0)
    {
        error = "Could not open " + portName + ".";
        return false;
    }
    fcntl (f, F_SETFL, 0);   // blocking writes from here on
    termios tio {};
    if (tcgetattr (f, &tio) == 0)
    {
        cfmakeraw (&tio);
        cfsetospeed (&tio, B57600);
        cfsetispeed (&tio, B57600);
        tcsetattr (f, TCSANOW, &tio);
    }
    fd = f;
    name = portName;
    return true;
}

void SerialPort::close()
{
    if (fd >= 0)
        ::close (fd);
    fd = -1;
    name = {};
}

bool SerialPort::isOpen() const { return fd >= 0; }

bool SerialPort::write (const void* data, size_t size)
{
    if (fd < 0)
        return false;
    auto* p = static_cast<const char*> (data);
    while (size > 0)
    {
        const auto n = ::write (fd, p, size);
        if (n <= 0)
            return false;
        p += n;
        size -= (size_t) n;
    }
    return true;
}

#endif

} // namespace thinkin
