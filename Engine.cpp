#include "Engine.h"
#include <map>
#include <functional>

using namespace juce;

namespace mdaw
{
//==============================================================================
void AudioAsset::buildPeaks()
{
    const int n = data.getNumSamples();
    peaks.assign ((size_t) (n / peakBlock + 1), 0.0f);
    for (int c = 0; c < data.getNumChannels(); ++c)
    {
        const float* d = data.getReadPointer (c);
        for (int i = 0; i < n; ++i)
        {
            auto& p = peaks[(size_t) (i / peakBlock)];
            p = jmax (p, std::abs (d[i]));
        }
    }
}

//==============================================================================
Engine::Engine()
{
    formatManager.addDefaultFormats();
    audioFormats.registerBasicFormats();
    master = std::make_unique<Track>();
    master->id = 0;
    master->type = TrackType::Bus;
    master->name = "MASTER";
    master->colour = Colour (0xff3fe0c5);
    writerThread.startThread();
    prepare (sampleRate, blockSize);
}

Engine::~Engine()
{
    if (recording.load()) finishRecording();
    deviceManager.removeAudioCallback (this);
    deviceManager.closeAudioDevice();
    const ScopedLock sl (lock);
    tracks.clear();
    master.reset();
    writerThread.stopThread (2000);
}

Colour Engine::nextColour()
{
    static const uint32 palette[] = { 0xff5aa9ff, 0xffff8f5a, 0xff8bdc6e, 0xffc48bff, 0xffffcf5c, 0xff57d6ff, 0xffff5d73, 0xff3fe0c5 };
    return Colour (palette[(size_t) (colourIndex++ % 8)]);
}

//==============================================================================
void Engine::prepareTrack (Track& t)
{
    t.buffer.setSize (2, blockSize, false, true, true);
    t.accum.setSize (2, blockSize, false, true, true);
    t.covered.assign ((size_t) blockSize, 0);
    t.gainL.reset (sampleRate, 0.02);
    t.gainR.reset (sampleRate, 0.02);
    for (auto& s : t.plugins)
        if (s->instance != nullptr)
        {
            s->instance->releaseResources();
            s->instance->setRateAndBufferSizeDetails (sampleRate, blockSize);
            s->instance->prepareToPlay (sampleRate, blockSize);
            const int ch = jmax (2, s->instance->getTotalNumInputChannels(), s->instance->getTotalNumOutputChannels());
            s->scratch.setSize (ch, blockSize, false, true, true);
        }
}

void Engine::prepare (double sr, int maxBlock)
{
    sampleRate = sr;
    blockSize = jmax (32, maxBlock);
    for (auto& t : tracks) prepareTrack (*t);
    if (master != nullptr) prepareTrack (*master);
    inputScratch.setSize (2, blockSize);
}

void Engine::audioDeviceAboutToStart (AudioIODevice* device)
{
    const double sr = device->getCurrentSampleRate();
    const int bs = device->getCurrentBufferSizeSamples();
    {
        const ScopedLock sl (lock);
        activeInputs = device->getActiveInputChannels().countNumberOfSetBits();
        const double oldRate = sampleRate;
        prepare (sr, bs);
        if (lastAssetRate > 0.0 && std::abs (oldRate - sr) > 0.5)
            reloadAssetsForRate();
        lastAssetRate = sr;
    }
    structureVersion++;
}

void Engine::reloadAssetsForRate()
{
    // called with the lock held: convert clip positions and reload audio at the new rate
    const double ratio = sampleRate / lastAssetRate;
    std::map<AudioAsset*, AssetPtr> reloaded;
    for (auto& t : tracks)
        for (auto& c : t->clips)
        {
            if (c.asset == nullptr) continue;
            auto it = reloaded.find (c.asset.get());
            if (it == reloaded.end())
            {
                String err;
                auto a = loadAsset (c.asset->file, err);
                it = reloaded.emplace (c.asset.get(), a != nullptr ? a : c.asset).first;
            }
            c.asset = it->second;
            c.start = (int64) (c.start * ratio);  c.offset = (int64) (c.offset * ratio);  c.length = (int64) (c.length * ratio);
            c.fadeIn = (int64) (c.fadeIn * ratio); c.fadeOut = (int64) (c.fadeOut * ratio);
        }
    position = (int64) (position.load() * ratio);
    loopStart = (int64) (loopStart.load() * ratio);
    loopEnd = (int64) (loopEnd.load() * ratio);
    clipVersion++;
}

//==============================================================================
// Edit
//==============================================================================
Track* Engine::addTrack (TrackType type, const String& name)
{
    auto t = std::make_unique<Track>();
    t->id = nextTrackId++;
    t->type = type;
    int count = 1;
    for (auto& x : tracks) if (x->type == type) ++count;
    t->name = name.isNotEmpty() ? name : String (type == TrackType::Audio ? "Audio " : type == TrackType::Bus ? "Bus " : "FX ") + String (count);
    t->colour = type == TrackType::Audio ? nextColour() : (type == TrackType::Bus ? Colour (0xff9aa7b8) : Colour (0xffc48bff));
    if (type == TrackType::FX) { t->sends[0].targetId = -1; }
    prepareTrack (*t);
    auto* raw = t.get();
    {
        const ScopedLock sl (lock);
        tracks.push_back (std::move (t));
    }
    structureVersion++;
    return raw;
}

void Engine::removeTrack (int id)
{
    std::unique_ptr<Track> removed;
    {
        const ScopedLock sl (lock);
        for (auto it = tracks.begin(); it != tracks.end(); ++it)
            if ((*it)->id == id) { removed = std::move (*it); tracks.erase (it); break; }
        for (auto& t : tracks)
        {
            if (t->outputId.load() == id) t->outputId = -1;
            for (auto& s : t->sends) if (s.targetId.load() == id) s.targetId = -1;
        }
    }
    removed.reset();
    structureVersion++;
    clipVersion++;
}

Track* Engine::findTrack (int id) const
{
    if (id == 0) return master.get();
    for (auto& t : tracks) if (t->id == id) return t.get();
    return nullptr;
}

void Engine::moveTrack (int id, int delta)
{
    const ScopedLock sl (lock);
    for (int i = 0; i < (int) tracks.size(); ++i)
        if (tracks[(size_t) i]->id == id)
        {
            const int j = jlimit (0, (int) tracks.size() - 1, i + delta);
            std::swap (tracks[(size_t) i], tracks[(size_t) j]);
            break;
        }
    structureVersion++;
}

void Engine::newProject()
{
    stop();
    std::vector<std::unique_ptr<Track>> old;
    std::vector<std::unique_ptr<PluginSlot>> oldMaster;
    {
        const ScopedLock sl (lock);
        old.swap (tracks);
        oldMaster.swap (master->plugins);
        master->volumeDb = 0.0f;
    }
    old.clear();
    oldMaster.clear();
    position = 0; loopOn = false; loopStart = 0; loopEnd = 0; tempo = 120.0; metronome = false;
    nextTrackId = 1; colourIndex = 0;
    projectFile = File();
    structureVersion++;
    clipVersion++;
}

int64 Engine::editLength() const
{
    int64 len = 0;
    for (auto& t : tracks) for (auto& c : t->clips) len = jmax (len, c.end());
    return len;
}

//==============================================================================
// Transport + recording
//==============================================================================
void Engine::play() { playing = true; }

void Engine::stop()
{
    if (recording.load()) finishRecording();
    playing = false;
}

void Engine::toggleRecord()
{
    if (recording.load()) { finishRecording(); return; }
    startRecording();
}

int Engine::recordLatency() const
{
    if (auto* d = deviceManager.getCurrentAudioDevice())
        return d->getInputLatencyInSamples() + d->getOutputLatencyInSamples();
    return 0;
}

File Engine::recordingsFolder() const
{
    File dir = projectFile.existsAsFile()
        ? projectFile.getParentDirectory().getChildFile (projectFile.getFileNameWithoutExtension() + " Audio")
        : File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Mateo DAW").getChildFile ("Recordings");
    dir.createDirectory();
    return dir;
}

void Engine::startRecording()
{
    bool any = false;
    for (auto& t : tracks) if (t->type == TrackType::Audio && t->arm.load()) any = true;
    if (! any) return;

    const auto dir = recordingsFolder();
    const auto stamp = Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S");
    for (auto& t : tracks)
    {
        if (t->type != TrackType::Audio || ! t->arm.load()) continue;
        auto file = dir.getNonexistentChildFile (File::createLegalFileName (t->name) + "_" + stamp, ".wav");
        std::unique_ptr<OutputStream> stream (file.createOutputStream());
        if (stream == nullptr) continue;
        WavAudioFormat wav;
        const int ch = t->inputStereo.load() ? 2 : 1;
        if (auto* writer = wav.createWriterFor (stream.get(), sampleRate, (unsigned int) ch, 24, {}, 0))
        {
            stream.release();
            auto tw = std::make_unique<AudioFormatWriter::ThreadedWriter> (writer, writerThread, 1 << 17);
            const ScopedLock sl (lock);
            t->recFile = file;
            t->recWriter = std::move (tw);
        }
    }
    recordStart = position.load();
    recording = true;
    playing = true;
}

void Engine::finishRecording()
{
    recording = false;
    struct Done { int trackId; File file; std::unique_ptr<AudioFormatWriter::ThreadedWriter> writer; };
    std::vector<Done> done;
    {
        const ScopedLock sl (lock);
        for (auto& t : tracks)
            if (t->recWriter != nullptr)
                done.push_back ({ t->id, t->recFile, std::move (t->recWriter) });
    }
    const int latency = recordLatency();
    for (auto& d : done)
    {
        d.writer.reset();      // flushes and closes the file
        String err;
        auto asset = loadAsset (d.file, err);
        auto* t = findTrack (d.trackId);
        if (asset == nullptr || t == nullptr || asset->data.getNumSamples() == 0) continue;
        Clip c;
        c.id = newClipId();
        c.asset = asset;
        c.start = recordStart - latency;
        c.length = asset->data.getNumSamples();
        if (c.start < 0) { c.offset = -c.start; c.length -= c.offset; c.start = 0; }
        c.name = d.file.getFileNameWithoutExtension();
        if (c.length > 0) addClip (*t, c);
    }
    if (onRecordingFinished) MessageManager::callAsync ([cb = onRecordingFinished] { cb(); });
}

//==============================================================================
// Audio files
//==============================================================================
AssetPtr Engine::loadAsset (const File& file, String& error)
{
    std::unique_ptr<AudioFormatReader> reader (audioFormats.createReaderFor (file));
    if (reader == nullptr) { error = file.getFileName() + ": unsupported or unreadable audio file."; return nullptr; }

    const int64 maxLen = (int64) (reader->sampleRate * 60.0 * 30.0);
    const int len = (int) std::min ((int64) reader->lengthInSamples, maxLen);
    const int ch = (int) jlimit (1u, 2u, reader->numChannels);
    AudioBuffer<float> raw (ch, jmax (1, len));
    raw.clear();
    reader->read (&raw, 0, len, 0, true, ch > 1);

    auto a = std::make_shared<AudioAsset>();
    a->file = file;
    if (std::abs (reader->sampleRate - sampleRate) < 0.5)
        a->data = std::move (raw);
    else
    {
        const double ratio = reader->sampleRate / sampleRate;
        const int outLen = jmax (1, (int) (len / ratio) - 4);
        a->data.setSize (ch, outLen);
        for (int c = 0; c < ch; ++c)
        {
            LagrangeInterpolator interp;
            interp.process (ratio, raw.getReadPointer (c), a->data.getWritePointer (c), outLen);
        }
    }
    a->buildPeaks();
    return a;
}

void Engine::addClip (Track& t, Clip c)
{
    if (c.id == 0) c.id = newClipId();
    {
        const ScopedLock sl (lock);
        t.clips.push_back (std::move (c));
    }
    clipVersion++;
}

bool Engine::importAudio (const File& file, Track* target, int64 at, String& error)
{
    auto asset = loadAsset (file, error);
    if (asset == nullptr) return false;
    if (target == nullptr || target->type != TrackType::Audio)
        target = addTrack (TrackType::Audio, file.getFileNameWithoutExtension());
    Clip c;
    c.asset = asset;
    c.start = jmax ((int64) 0, at);
    c.length = asset->data.getNumSamples();
    c.name = file.getFileNameWithoutExtension();
    addClip (*target, c);
    return true;
}

//==============================================================================
// Plugins
//==============================================================================
bool Engine::addPlugin (Track& t, const PluginDescription& desc, String& error)
{
    auto inst = formatManager.createPluginInstance (desc, sampleRate, blockSize, error);
    if (inst == nullptr) return false;

    auto layout = inst->getBusesLayout();
    if (layout.inputBuses.size() > 0)  layout.inputBuses.getReference (0)  = AudioChannelSet::stereo();
    if (layout.outputBuses.size() > 0) layout.outputBuses.getReference (0) = AudioChannelSet::stereo();
    if (inst->checkBusesLayoutSupported (layout)) inst->setBusesLayout (layout);
    inst->setRateAndBufferSizeDetails (sampleRate, blockSize);
    inst->prepareToPlay (sampleRate, blockSize);

    auto slot = std::make_unique<PluginSlot>();
    const int ch = jmax (2, inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels());
    slot->scratch.setSize (ch, blockSize);
    slot->instance = std::move (inst);
    {
        const ScopedLock sl (lock);
        t.plugins.push_back (std::move (slot));
    }
    structureVersion++;
    return true;
}

void Engine::removePlugin (Track& t, int index)
{
    std::unique_ptr<PluginSlot> removed;
    {
        const ScopedLock sl (lock);
        if (index < 0 || index >= (int) t.plugins.size()) return;
        removed = std::move (t.plugins[(size_t) index]);
        t.plugins.erase (t.plugins.begin() + index);
    }
    if (removed != nullptr && removed->instance != nullptr) removed->instance->releaseResources();
    removed.reset();
    structureVersion++;
}

//==============================================================================
// Processing
//==============================================================================
void Engine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                               const AudioIODeviceCallbackContext&)
{
    if (rendering.load())
    {
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], n);
        return;
    }
    const auto t0 = Time::getHighResolutionTicks();
    processBlock (in, numIn, out, numOut, n, true);
    const double used = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
    cpuLoad = (float) (used / (n / sampleRate));
}

void Engine::processBlock (const float* const* in, int numIn, float* const* out, int numOut, int n, bool advance)
{
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], n);

    for (int offset = 0; offset < n; offset += blockSize)
    {
        const int len = jmin (blockSize, n - offset);
        const ScopedLock sl (lock);
        const int64 pos = position.load();
        const bool play = playing.load();
        const int64 ls = loopStart.load(), le = loopEnd.load();
        int64 newPos = pos + len;

        if (play && loopOn.load() && ! recording.load() && le > ls && pos < le && pos + len >= le)
        {
            const int first = (int) (le - pos);
            processSegment (in, numIn, out, numOut, offset, first, pos, true);
            if (len > first) processSegment (in, numIn, out, numOut, offset + first, len - first, ls, true);
            newPos = ls + (len - first);
        }
        else
        {
            processSegment (in, numIn, out, numOut, offset, len, pos, play);
        }

        if (play && advance)
        {
            int64 expected = pos;
            position.compare_exchange_strong (expected, newPos);   // keep a locate made by the UI meanwhile
        }
    }
}

void Engine::renderClips (Track& t, int n, int64 pos)
{
    const int64 segEnd = pos + n;
    std::fill (t.covered.begin(), t.covered.begin() + n, 0);
    float* bl = t.buffer.getWritePointer (0);
    float* br = t.buffer.getWritePointer (1);

    // newest clip (last in the list) wins where clips overlap
    for (int k = (int) t.clips.size() - 1; k >= 0; --k)
    {
        const auto& c = t.clips[(size_t) k];
        if (c.asset == nullptr || c.end() <= pos || c.start >= segEnd) continue;
        const auto& data = c.asset->data;
        const int total = data.getNumSamples();
        const float* dl = data.getReadPointer (0);
        const float* dr = data.getNumChannels() > 1 ? data.getReadPointer (1) : dl;
        const float g = dbToGain (c.gainDb);
        const int64 s0 = jmax (pos, c.start), s1 = jmin (segEnd, c.end());
        for (int64 tt = s0; tt < s1; ++tt)
        {
            const int i = (int) (tt - pos);
            if (t.covered[(size_t) i]) continue;
            t.covered[(size_t) i] = 1;
            const int64 src = c.offset + (tt - c.start);
            if (src < 0 || src >= total) continue;
            float env = g;
            if (c.fadeIn > 0 && tt - c.start < c.fadeIn)  env *= (float) (tt - c.start) / (float) c.fadeIn;
            if (c.fadeOut > 0 && c.end() - tt < c.fadeOut) env *= (float) (c.end() - tt) / (float) c.fadeOut;
            bl[i] += dl[src] * env;
            br[i] += dr[src] * env;
        }
    }
}

void Engine::processTrackChain (Track& t, int n)
{
    for (auto& slot : t.plugins)
    {
        if (slot->instance == nullptr || slot->bypass.load()) continue;
        auto& sc = slot->scratch;
        const int ch = sc.getNumChannels();
        for (int c = 0; c < ch; ++c)
        {
            if (c < 2) sc.copyFrom (c, 0, t.buffer, c, 0, n);
            else       sc.clear (c, 0, n);
        }
        AudioBuffer<float> view (sc.getArrayOfWritePointers(), ch, n);
        midi.clear();
        slot->instance->processBlock (view, midi);
        const int outs = slot->instance->getTotalNumOutputChannels();
        t.buffer.copyFrom (0, 0, sc, 0, 0, n);
        t.buffer.copyFrom (1, 0, sc, outs > 1 ? 1 : 0, 0, n);
    }
}

void Engine::processSegment (const float* const* in, int numIn, float* const* out, int numOut, int offset, int n, int64 pos, bool play)
{
    auto inPtr = [&] (int ch) -> const float*
    {
        return (in != nullptr && ch >= 0 && ch < numIn && in[ch] != nullptr) ? in[ch] + offset : nullptr;
    };

    bool anySolo = false;
    for (auto& t : tracks)
    {
        if (t->type == TrackType::Audio && t->solo.load()) anySolo = true;
        if (t->type != TrackType::Audio) t->accum.clear (0, n);
    }
    master->accum.clear (0, n);

    auto applyFaderAndRoute = [&] (Track& t, Track* dest, bool muted)
    {
        auto& b = t.buffer;
        // pre-fader sends
        for (auto& s : t.sends)
        {
            if (! s.pre.load()) continue;
            if (auto* fx = findTrack (s.targetId.load()); fx != nullptr && fx != &t && fx->type == TrackType::FX)
            {
                const float g = dbToGain (s.levelDb.load());
                fx->accum.addFrom (0, 0, b, 0, 0, n, g);
                fx->accum.addFrom (1, 0, b, 1, 0, n, g);
            }
        }
        // fader + constant-power pan (0 dB at centre)
        const float g = muted ? 0.0f : dbToGain (t.volumeDb.load());
        const float p = jlimit (-1.0f, 1.0f, t.pan.load());
        const float a = (p + 1.0f) * MathConstants<float>::pi * 0.25f;
        t.gainL.setTargetValue (g * std::cos (a) * MathConstants<float>::sqrt2);
        t.gainR.setTargetValue (g * std::sin (a) * MathConstants<float>::sqrt2);
        float* l = b.getWritePointer (0);
        float* r = b.getWritePointer (1);
        if (t.gainL.isSmoothing() || t.gainR.isSmoothing())
            for (int i = 0; i < n; ++i) { l[i] *= t.gainL.getNextValue(); r[i] *= t.gainR.getNextValue(); }
        else
        {
            FloatVectorOperations::multiply (l, t.gainL.getCurrentValue(), n);
            FloatVectorOperations::multiply (r, t.gainR.getCurrentValue(), n);
        }
        // post-fader sends
        for (auto& s : t.sends)
        {
            if (s.pre.load()) continue;
            if (auto* fx = findTrack (s.targetId.load()); fx != nullptr && fx != &t && fx->type == TrackType::FX)
            {
                const float sg = dbToGain (s.levelDb.load());
                fx->accum.addFrom (0, 0, b, 0, 0, n, sg);
                fx->accum.addFrom (1, 0, b, 1, 0, n, sg);
            }
        }
        if (dest != nullptr)
        {
            dest->accum.addFrom (0, 0, b, 0, 0, n);
            dest->accum.addFrom (1, 0, b, 1, 0, n);
        }
        const float pl = b.getMagnitude (0, 0, n), pr = b.getMagnitude (1, 0, n);
        if (pl > t.meterL.load()) t.meterL = pl;
        if (pr > t.meterR.load()) t.meterR = pr;
    };

    for (auto type : { TrackType::Audio, TrackType::Bus, TrackType::FX })
    {
        for (auto& tp : tracks)
        {
            auto& t = *tp;
            if (t.type != type) continue;
            auto& b = t.buffer;
            b.clear (0, n);

            if (type == TrackType::Audio)
            {
                if (play) renderClips (t, n, pos);
                const int ch = t.inputChannel.load();
                const bool stereo = t.inputStereo.load();
                const float* l = inPtr (ch);
                const float* r = stereo ? inPtr (ch + 1) : l;
                if (t.monitor.load() && l != nullptr)
                {
                    b.addFrom (0, 0, l, n);
                    b.addFrom (1, 0, r != nullptr ? r : l, n);
                }
                if (recording.load() && play && t.arm.load() && t.recWriter != nullptr && l != nullptr && (! stereo || r != nullptr))
                {
                    const float* chans[2] = { l, r };
                    t.recWriter->write (chans, n);
                }
            }
            else
            {
                b.copyFrom (0, 0, t.accum, 0, 0, n);
                b.copyFrom (1, 0, t.accum, 1, 0, n);
            }

            processTrackChain (t, n);

            Track* dest = master.get();
            if (type != TrackType::FX)
                if (auto* bus = findTrack (t.outputId.load()); bus != nullptr && bus != &t && bus->type == TrackType::Bus && bus->id != 0)
                    dest = bus;
            const bool muted = t.mute.load() || (type == TrackType::Audio && anySolo && ! t.solo.load());
            applyFaderAndRoute (t, dest, muted);
        }
    }

    // master
    auto& m = *master;
    m.buffer.copyFrom (0, 0, m.accum, 0, 0, n);
    m.buffer.copyFrom (1, 0, m.accum, 1, 0, n);
    processTrackChain (m, n);
    applyFaderAndRoute (m, nullptr, m.mute.load());

    if (numOut >= 2 && out[0] != nullptr && out[1] != nullptr)
    {
        FloatVectorOperations::add (out[0] + offset, m.buffer.getReadPointer (0), n);
        FloatVectorOperations::add (out[1] + offset, m.buffer.getReadPointer (1), n);
    }
    else if (numOut == 1 && out[0] != nullptr)
    {
        FloatVectorOperations::addWithMultiply (out[0] + offset, m.buffer.getReadPointer (0), 0.5f, n);
        FloatVectorOperations::addWithMultiply (out[0] + offset, m.buffer.getReadPointer (1), 0.5f, n);
    }

    // metronome (not part of the mix / export)
    if (play && metronome.load() && ! rendering.load() && numOut > 0)
    {
        const double spb = sampleRate * 60.0 / jmax (20.0, tempo.load());
        const double clickLen = 0.03 * sampleRate;
        for (int i = 0; i < n; ++i)
        {
            const double beatPos = (double) (pos + i) / spb;
            const int64 beat = (int64) std::floor (beatPos);
            const double inBeat = (beatPos - (double) beat) * spb;
            if (inBeat >= clickLen) continue;
            const double tt = inBeat / sampleRate;
            const double f = (beat % beatsPerBar == 0) ? 1600.0 : 1000.0;
            const float v = (float) (0.35 * std::exp (-tt * 90.0) * std::sin (MathConstants<double>::twoPi * f * tt));
            for (int c = 0; c < jmin (2, numOut); ++c) if (out[c] != nullptr) out[c][offset + i] += v;
        }
    }
}

//==============================================================================
// Mixdown
//==============================================================================
bool Engine::renderToFile (const File& file, int64 start, int64 end, double tailSeconds,
                           const std::function<bool (float)>& progress, String& error)
{
    if (end <= start) { error = "Nothing to export (the project is empty)."; return false; }
    file.deleteFile();
    std::unique_ptr<OutputStream> stream (file.createOutputStream());
    if (stream == nullptr) { error = "Cannot write " + file.getFullPathName(); return false; }
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> writer (wav.createWriterFor (stream.get(), sampleRate, 2, 24, {}, 0));
    if (writer == nullptr) { error = "Cannot create the WAV writer."; return false; }
    stream.release();

    const bool wasPlaying = playing.load();
    playing = false;
    rendering = true;
    Thread::sleep (80);                        // let the device callback switch to silence

    const int64 total = (end - start) + (int64) (tailSeconds * sampleRate);
    AudioBuffer<float> buf (2, blockSize);
    float* outs[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
    int64 done = 0;
    bool ok = true;
    while (done < total)
    {
        const int len = (int) jmin ((int64) blockSize, total - done);
        buf.clear();
        {
            const ScopedLock sl (lock);
            const int64 pos = start + done;
            processSegment (nullptr, 0, outs, 2, 0, len, pos, pos < end);
        }
        writer->writeFromAudioSampleBuffer (buf, 0, len);
        done += len;
        if (progress && ! progress ((float) done / (float) total)) { ok = false; error = "Export cancelled."; break; }
    }
    writer.reset();
    rendering = false;
    playing = wasPlaying;
    if (! ok) file.deleteFile();
    return ok;
}

//==============================================================================
// Project files
//==============================================================================
static double toSec (int64 s, double sr) { return (double) s / sr; }
static int64 toSmp (double sec, double sr) { return (int64) std::llround (sec * sr); }

bool Engine::saveProject (const File& file, String& error)
{
    XmlElement root ("MATEODAW");
    root.setAttribute ("version", 1);
    root.setAttribute ("tempo", tempo.load());
    root.setAttribute ("beatsPerBar", beatsPerBar);
    root.setAttribute ("loopOn", loopOn.load());
    root.setAttribute ("loopStart", toSec (loopStart.load(), sampleRate));
    root.setAttribute ("loopEnd", toSec (loopEnd.load(), sampleRate));
    root.setAttribute ("metronome", metronome.load());
    root.setAttribute ("position", toSec (position.load(), sampleRate));

    auto writeTrack = [&] (Track& t, XmlElement& e)
    {
        e.setAttribute ("id", t.id);
        e.setAttribute ("type", (int) t.type);
        e.setAttribute ("name", t.name);
        e.setAttribute ("colour", t.colour.toString());
        e.setAttribute ("volume", t.volumeDb.load());
        e.setAttribute ("pan", t.pan.load());
        e.setAttribute ("mute", t.mute.load());
        e.setAttribute ("solo", t.solo.load());
        e.setAttribute ("monitor", t.monitor.load());
        e.setAttribute ("arm", t.arm.load());
        e.setAttribute ("input", t.inputChannel.load());
        e.setAttribute ("stereoIn", t.inputStereo.load());
        e.setAttribute ("output", t.outputId.load());
        for (int i = 0; i < Track::numSends; ++i)
        {
            auto* s = e.createNewChildElement ("SEND");
            s->setAttribute ("index", i);
            s->setAttribute ("target", t.sends[i].targetId.load());
            s->setAttribute ("level", t.sends[i].levelDb.load());
            s->setAttribute ("pre", t.sends[i].pre.load());
        }
        for (auto& slot : t.plugins)
        {
            if (slot->instance == nullptr) continue;
            auto* pe = e.createNewChildElement ("PLUGIN");
            pe->setAttribute ("bypass", slot->bypass.load());
            pe->addChildElement (slot->instance->getPluginDescription().createXml().release());
            MemoryBlock mb;
            slot->instance->getStateInformation (mb);
            pe->setAttribute ("state", mb.toBase64Encoding());
        }
        for (auto& c : t.clips)
        {
            if (c.asset == nullptr) continue;
            auto* ce = e.createNewChildElement ("CLIP");
            ce->setAttribute ("file", c.asset->file.getFullPathName());
            ce->setAttribute ("relFile", c.asset->file.getRelativePathFrom (file.getParentDirectory()));
            ce->setAttribute ("start", toSec (c.start, sampleRate));
            ce->setAttribute ("offset", toSec (c.offset, sampleRate));
            ce->setAttribute ("length", toSec (c.length, sampleRate));
            ce->setAttribute ("gain", c.gainDb);
            ce->setAttribute ("fadeIn", toSec (c.fadeIn, sampleRate));
            ce->setAttribute ("fadeOut", toSec (c.fadeOut, sampleRate));
            ce->setAttribute ("name", c.name);
        }
    };

    {
        const ScopedLock sl (lock);
        for (auto& t : tracks) writeTrack (*t, *root.createNewChildElement ("TRACK"));
        writeTrack (*master, *root.createNewChildElement ("MASTER"));
    }

    if (! root.writeTo (file)) { error = "Cannot write " + file.getFullPathName(); return false; }
    projectFile = file;
    return true;
}

bool Engine::loadProject (const File& file, String& error)
{
    auto root = XmlDocument::parse (file);
    if (root == nullptr || ! root->hasTagName ("MATEODAW")) { error = "Not a Mateo DAW project."; return false; }

    newProject();
    tempo = root->getDoubleAttribute ("tempo", 120.0);
    beatsPerBar = root->getIntAttribute ("beatsPerBar", 4);
    loopOn = root->getBoolAttribute ("loopOn");
    loopStart = toSmp (root->getDoubleAttribute ("loopStart"), sampleRate);
    loopEnd = toSmp (root->getDoubleAttribute ("loopEnd"), sampleRate);
    metronome = root->getBoolAttribute ("metronome");
    position = toSmp (root->getDoubleAttribute ("position"), sampleRate);

    std::map<String, AssetPtr> assets;
    StringArray problems;
    int maxId = 0;

    auto readTrack = [&] (Track& t, const XmlElement& e)
    {
        t.name = e.getStringAttribute ("name", t.name);
        t.colour = Colour::fromString (e.getStringAttribute ("colour", t.colour.toString()));
        t.volumeDb = (float) e.getDoubleAttribute ("volume");
        t.pan = (float) e.getDoubleAttribute ("pan");
        t.mute = e.getBoolAttribute ("mute");
        t.solo = e.getBoolAttribute ("solo");
        t.monitor = e.getBoolAttribute ("monitor");
        t.arm = e.getBoolAttribute ("arm");
        t.inputChannel = e.getIntAttribute ("input");
        t.inputStereo = e.getBoolAttribute ("stereoIn");
        t.outputId = e.getIntAttribute ("output", -1);
        for (auto* s : e.getChildWithTagNameIterator ("SEND"))
        {
            const int i = s->getIntAttribute ("index");
            if (i < 0 || i >= Track::numSends) continue;
            t.sends[i].targetId = s->getIntAttribute ("target", -1);
            t.sends[i].levelDb = (float) s->getDoubleAttribute ("level", -6.0);
            t.sends[i].pre = s->getBoolAttribute ("pre");
        }
        for (auto* pe : e.getChildWithTagNameIterator ("PLUGIN"))
        {
            PluginDescription desc;
            if (auto* d = pe->getFirstChildElement(); d == nullptr || ! desc.loadFromXml (*d)) continue;
            String err;
            if (! addPlugin (t, desc, err)) { problems.add (desc.name + ": " + err); continue; }
            auto& slot = *t.plugins.back();
            slot.bypass = pe->getBoolAttribute ("bypass");
            MemoryBlock mb;
            if (mb.fromBase64Encoding (pe->getStringAttribute ("state")))
                slot.instance->setStateInformation (mb.getData(), (int) mb.getSize());
        }
        for (auto* ce : e.getChildWithTagNameIterator ("CLIP"))
        {
            File f = file.getParentDirectory().getChildFile (ce->getStringAttribute ("relFile"));
            if (! f.existsAsFile()) f = File (ce->getStringAttribute ("file"));
            auto& a = assets[f.getFullPathName()];
            if (a == nullptr)
            {
                String err;
                a = loadAsset (f, err);
                if (a == nullptr) { problems.add ("Missing audio: " + f.getFullPathName()); continue; }
            }
            Clip c;
            c.asset = a;
            c.start = toSmp (ce->getDoubleAttribute ("start"), sampleRate);
            c.offset = toSmp (ce->getDoubleAttribute ("offset"), sampleRate);
            c.length = toSmp (ce->getDoubleAttribute ("length"), sampleRate);
            c.gainDb = (float) ce->getDoubleAttribute ("gain");
            c.fadeIn = toSmp (ce->getDoubleAttribute ("fadeIn"), sampleRate);
            c.fadeOut = toSmp (ce->getDoubleAttribute ("fadeOut"), sampleRate);
            c.name = ce->getStringAttribute ("name");
            addClip (t, c);
        }
    };

    for (auto* te : root->getChildWithTagNameIterator ("TRACK"))
    {
        auto* t = addTrack ((TrackType) jlimit (0, 2, te->getIntAttribute ("type")));
        t->id = te->getIntAttribute ("id", t->id);
        maxId = jmax (maxId, t->id);
        readTrack (*t, *te);
    }
    if (auto* me = root->getChildByName ("MASTER")) readTrack (*master, *me);
    nextTrackId = maxId + 1;
    projectFile = file;
    structureVersion++;
    clipVersion++;
    if (! problems.isEmpty()) error = problems.joinIntoString ("\n");
    return true;
}

StringArray Engine::inputNames() const
{
    StringArray names;
    if (auto* d = deviceManager.getCurrentAudioDevice())
    {
        const auto all = d->getInputChannelNames();
        const auto active = d->getActiveInputChannels();
        for (int i = 0; i < all.size(); ++i) if (active[i]) names.add (all[i]);
    }
    return names;
}
} // namespace mdaw
