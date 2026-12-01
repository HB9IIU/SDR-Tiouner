#pragma once
#include "dect2/multi_receiver.h"
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>

struct MultiCommand {
    enum Action { RadioStart, RadioStop, RadioRefresh, ChannelCreate, ChannelSet, GainSet, UdpSet, Calibrate, AlignCapture, PositionCapture, CalibrationPromptSeen, Shutdown, RecordSet, RecordOpen, LnbSet, DecodeSet, IgnoreSet, GainOptimise, MirrorSet, ResetSettings } action;
    int device = -1;
    unsigned id = 0;
    double gain = 30;
    bool automaticGain = true;
    dect2::ChannelConfig channel;
    double centreMhz = 10495;         // PositionCapture: satellite centre of the RX window; IgnoreSet: the frequency of the station
    bool beaconOn = false;           // GainOptimise: switch the beacon on first
    bool ignore = true;              // IgnoreSet: false takes the station up again
    bool cancel = false;             // GainOptimise: stop a running one
    bool mirrored = false;           // MirrorSet: turn the spectrum of this radio round
    int align = 1;                   // AlignCapture: 0 left, 1 centre, 2 right
    bool udpEnabled = true;          // UdpSet: where the untouched TS of every running channel goes
    std::string udpHost = "127.0.0.1";
    int udpPort = 19000;
    bool record = false;             // RecordSet: record the transport stream of every running channel to files
    double lnbMhz = 9750;            // LnbSet: the LNB local oscillator used with the radio `device`
    double decodeRatio = 0.6;        // DecodeSet: the part of the beacon's height a station needs to get a channel
};
class MultiWeb {
public:
    explicit MultiWeb(dect2::MultiReceiver& receiver);
    ~MultiWeb();
    bool start(int port, int videoBase, std::string& error);
    void stop();
    bool takeCommand(MultiCommand& command);
    // True when the last open page was closed at least this long ago and none has been opened since. False if no page was ever open.
    bool pagesClosed(std::chrono::seconds wait) const;
    void setRadios(const std::vector<dect2::DeviceInfo>& radios, int selected, double gain = 30);
    void setMessage(const std::string& message);
    // The LNB local oscillator (MHz) of each listed radio, in the order of setRadios
    void setLnbs(const std::vector<double>& mhz);
    // A notice the page shows as a popup (a toast) once: something the user should know and that the status line is too small for
    // centred: a popup in the middle of the page that closes by itself when the capture is running (for "please wait"), else a toast
    void setNotice(const std::string& text, bool centred = false);
    void setPublisher(unsigned id, const std::string& status);
    void setUdpOutput(unsigned id, const std::string& address);
    void setUdpSettings(bool enabled, const std::string& host, int basePort);
    // The calibration status of the frequency correction as a JSON object, passed through to the page ("calibration" in the state)
    void setCalibration(const std::string& json);
    // The load of this program on the PC (see multi_load.h) as a JSON object, passed through to the page ("load" in the state)
    void setInfoFolder(const std::filesystem::path& folder);   // the "Tested radios" page and its pictures; call before start()
    void setHeardFile(const std::filesystem::path& file);   // the stations heard (heard.csv); call before start()
    void setHeardOnAir(const std::string& csv);             // the transmissions still going on, same columns
    void setLoad(const std::string& json);   // shown on the page, which edits them with /api/udp   // "" = no UDP stream for the channel right now
    std::vector<uint16_t> batcFrame() const;
    void setDecodeRatio(double ratio);
    void setGainOptimise(const std::string& json);   // progress and result of "Optimise gain" ("gainOptimise" in the state)
    // The ignored transmissions as a JSON array ("ignored" in the state)
    void setIgnored(const std::string& json);
    // The recording as a JSON object, passed through to the page ("recording" in the state)
    void setRecording(const std::string& json);
    // Whether a newer release is out, as a JSON object, passed through to the page (the update entry of the state)
    void setUpdate(const std::string& json);
private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};
