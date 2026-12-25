#pragma once
#include "Core.h"
#include <memory>
#include <string>
namespace sl {
class Host {
public:
    Host();
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;
    bool preview(const std::string&, double volume, bool loop, std::string& error);
    void stop();
    void setPreviewVolume(double);
    // Seconds into the active preview, or a negative value when nothing is playing.
    double previewPosition();
    bool insertAudio(const std::string&, std::string& error);
    // V0.1 intentionally creates a new track; undo/rollback is safe for existing FX.
    bool createInstrument(const Plan&, std::string& error);
    // A folder with a MIDI track and one track per pad, so each sound gets its own FX and pan.
    bool createKitTracks(const Plan&, std::string& error);
    std::string setting(const char*) const;
    void setting(const char*, const std::string&);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
