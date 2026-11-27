#pragma once
// Mateo DAW - audio engine: tracks (audio / bus / FX), clips, recording, sends, inserts, master.

#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <memory>
#include <vector>

namespace mdaw
{
using int64 = juce::int64;

enum class TrackType { Audio = 0, Bus = 1, FX = 2 };

//==============================================================================
/** Audio file held in memory at the engine sample rate. */
struct AudioAsset
{
    juce::File file;
    juce::AudioBuffer<float> data;
    std::vector<float> peaks;                  // max |x| per peakBlock samples (for waveforms)
    static constexpr int peakBlock = 256;
    void buildPeaks();
};
using AssetPtr = std::shared_ptr<AudioAsset>;

struct Clip
{
    int id = 0;
    AssetPtr asset;
    int64 start = 0, offset = 0, length = 0;    // samples (timeline start, offset into the file, length)
    float gainDb = 0.0f;
    int64 fadeIn = 0, fadeOut = 0;
    juce::String name;
    int64 end() const { return start + length; }
};

struct Send
{
    std::atomic<int> targetId { -1 };          // FX track id, -1 = none
    std::atomic<float> levelDb { -6.0f };
    std::atomic<bool> pre { false };
};

struct PluginSlot
{
    std::unique_ptr<juce::AudioPluginInstance> instance;
    std::atomic<bool> bypass { false };
    juce::AudioBuffer<float> scratch;
};

struct Track
{
    int id = 0;
    TrackType type = TrackType::Audio;
    juce::String name;
    juce::Colour colour;

    std::atomic<float> volumeDb { 0.0f }, pan { 0.0f };
    std::atomic<bool> mute { false }, solo { false }, arm { false }, monitor { false };
    std::atomic<int> inputChannel { 0 };       // index into the active device inputs
    std::atomic<bool> inputStereo { false };
    std::atomic<int> outputId { -1 };          // bus track id, -1 = master

    static constexpr int numSends = 4;
    Send sends[numSends];

    std::vector<std::unique_ptr<PluginSlot>> plugins;   // guarded by Engine::lock
    std::vector<Clip> clips;                            // guarded by Engine::lock

    // runtime
    juce::AudioBuffer<float> buffer, accum;
    std::vector<char> covered;                 // "newest clip wins" mask per block
    juce::LinearSmoothedValue<float> gainL { 1.0f }, gainR { 1.0f };
    std::atomic<float> meterL { 0.0f }, meterR { 0.0f };

    // recording
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> recWriter;
    juce::File recFile;
};

//==============================================================================
class Engine : public juce::AudioIODeviceCallback
{
public:
    Engine();
    ~Engine() override;

    // ---- devices / plugins ----
    juce::AudioDeviceManager deviceManager;
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    juce::AudioFormatManager audioFormats;

    // ---- edit ----
    juce::CriticalSection lock;
    std::vector<std::unique_ptr<Track>> tracks;
    std::unique_ptr<Track> master;
    std::atomic<int> structureVersion { 0 };        // incremented on track add/remove/rename etc.
    std::atomic<int> clipVersion { 0 };             // incremented on clip changes

    // ---- transport ----
    std::atomic<int64> position { 0 };
    std::atomic<bool> playing { false }, recording { false }, loopOn { false }, metronome { false };
    std::atomic<int64> loopStart { 0 }, loopEnd { 0 };
    std::atomic<double> tempo { 120.0 };
    int beatsPerBar = 4;
    double sampleRate = 48000.0;
    int blockSize = 512;
    std::atomic<float> cpuLoad { 0.0f };

    // ---- edit API (message thread) ----
    Track* addTrack (TrackType, const juce::String& name = {});
    void removeTrack (int id);
    Track* findTrack (int id) const;
    void moveTrack (int id, int delta);
    void newProject();

    void play();
    void stop();
    void toggleRecord();
    void setPosition (int64 p) { position = juce::jmax ((int64) 0, p); }
    int64 editLength() const;

    AssetPtr loadAsset (const juce::File&, juce::String& error);
    bool importAudio (const juce::File&, Track* target, int64 at, juce::String& error);
    void addClip (Track&, Clip);
    int newClipId() { return nextClipId++; }

    bool addPlugin (Track&, const juce::PluginDescription&, juce::String& error);
    void removePlugin (Track&, int index);

    bool saveProject (const juce::File&, juce::String& error);
    bool loadProject (const juce::File&, juce::String& error);
    juce::File projectFile;
    juce::File recordingsFolder() const;

    /** Offline mixdown of [start, end) + tail into a 24-bit WAV. progress returns false to cancel. */
    bool renderToFile (const juce::File&, int64 start, int64 end, double tailSeconds,
                       const std::function<bool (float)>& progress, juce::String& error);

    juce::StringArray inputNames() const;
    int numActiveInputs() const { return activeInputs; }
    int recordLatency() const;      // samples to shift recordings by (input + output latency)

    // ---- core processing (also used offline / by tests) ----
    void processBlock (const float* const* in, int numIn, float* const* out, int numOut, int n, bool advanceTransport = true);
    void prepare (double sr, int maxBlock);

    // ---- AudioIODeviceCallback ----
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}

    std::function<void()> onRecordingFinished;

private:
    void processSegment (const float* const* in, int numIn, float* const* out, int numOut, int offset, int n, int64 pos, bool play);
    void renderClips (Track&, int n, int64 pos);
    void processTrackChain (Track&, int n);
    void prepareTrack (Track&);
    void startRecording();
    void finishRecording();
    void reloadAssetsForRate();
    juce::Colour nextColour();

    int nextTrackId = 1, nextClipId = 1, colourIndex = 0, activeInputs = 0;
    std::atomic<bool> rendering { false };
    int64 recordStart = 0;
    juce::TimeSliceThread writerThread { "Mateo DAW recorder" };
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> inputScratch;
    double lastAssetRate = 0.0;
};

inline float dbToGain (float db) { return db <= -59.9f ? 0.0f : std::pow (10.0f, db * 0.05f); }
} // namespace mdaw
