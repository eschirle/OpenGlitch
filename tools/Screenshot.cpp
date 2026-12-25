// Renders the plugin editor to a PNG without a display server. Used to
// preview and document the UI (and usable from CI).
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <array>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    OpenGlitchAudioProcessor processor;

    // Run some audio through the free-running sequencer so the snapshot
    // shows the playhead, lamp and LCD in their live state.
    // Dial in a photogenic LFO cascade for the scope: LFO1 sine -> filter,
    // LFO2 triangle -> LFO1 rate (the warp becomes visible in the trace).
    auto setParam = [&processor] (const char* id, float value)
    {
        auto* p = processor.apvts.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    setParam ("lfo1_shape", 0.0f);
    setParam ("lfo1_rate", 4.0f);
    setParam ("lfo1_depth", 0.85f);
    setParam ("lfo1_target", (float) lfo::filterFreq);
    setParam ("lfo2_shape", 1.0f);
    setParam ("lfo2_rate", 5.0f);
    setParam ("lfo2_depth", 0.6f);
    setParam ("lfo2_target", (float) lfo::lfo1Rate);

    auto option = [argc, argv] (const char* name) -> juce::String
    {
        for (int a = 2; a < argc - 1; ++a)
            if (juce::String (argv[a]) == name)
                return argv[a + 1];
        return {};
    };
    auto flag = [argc, argv] (const char* name)
    {
        for (int a = 2; a < argc; ++a)
            if (juce::String (argv[a]) == name)
                return true;
        return false;
    };
    // Regions as { start 16th, length, effect } -> cell values.
    auto cellsOf = [] (std::initializer_list<std::array<int, 3>> regions, int size)
    {
        std::vector<int> cells ((size_t) size, 0);
        for (const auto& r : regions)
        {
            cells[(size_t) r[0]] = r[2];
            for (int k = 1; k < r[1]; ++k)
                cells[(size_t) (r[0] + k)] = OpenGlitchAudioProcessor::tieValue;
        }
        return cells;
    };

    // "--song" switches to Song mode with a demo arrangement across 4 bars;
    // "--zoom 1|2|4" picks the bars on screen.
    if (flag ("--song"))
    {
        setParam ("seq_mode", 1.0f);
        processor.writeSongCells (0, cellsOf ({ { 0, 2, 3 }, { 6, 2, 7 }, { 10, 2, 6 }, { 14, 4, 5 },
                                                { 20, 4, 1 }, { 26, 2, 9 }, { 30, 2, 2 },
                                                { 32, 8, 8 }, { 44, 2, 4 },
                                                { 48, 1, 3 }, { 50, 1, 3 }, { 52, 1, 3 },
                                                { 54, 4, 7 }, { 60, 4, 1 } }, 64));
        processor.setSongBars (24);
    }
    if (auto zoom = option ("--zoom"); zoom.isNotEmpty())
        processor.setTimelineZoom (zoom.getIntValue());
    // "--swing 0.25" (0..0.5) draws the off-beat 16ths and regions swung;
    // "--snap 0|1|2" picks 1/16, 1/32 or 1/16T for the SNAP button.
    if (auto swing = option ("--swing"); swing.isNotEmpty())
        setParam ("seq_swing", swing.getFloatValue());
    if (auto snap = option ("--snap"); snap.isNotEmpty())
        processor.setTimelineSnap ((glitch::Snap) snap.getIntValue());
    // "--meter 7/8" sets the session meter (no host here to report one).
    if (auto meter = option ("--meter"); meter.isNotEmpty())
        processor.setManualMeter (glitch::meterFromString (meter, {}));

    // "--length 32" makes the loop two bars, with a second bar to show.
    if (auto length = option ("--length"); length.isNotEmpty())
    {
        const auto second = cellsOf ({ { 0, 4, 9 }, { 6, 2, 5 }, { 10, 1, 3 }, { 11, 1, 3 }, { 12, 4, 1 } }, 16);
        auto cells = processor.getLoopCells();
        std::copy (second.begin(), second.end(), cells.begin() + 16);
        processor.setLoopCells (cells);
        setParam ("seq_length", (float) length.getIntValue());
    }

    // "--set g2_retrig_link=1" sets any one parameter.
    if (auto set = option ("--set"); set.isNotEmpty())
        setParam (set.upToFirstOccurrenceOf ("=", false, false).toRawUTF8(),
                  set.fromFirstOccurrenceOf ("=", false, false).getFloatValue());

    // "--original" shows OpenGlitch's own version of the effects.
    if (flag ("--original"))
        for (int n = OpenGlitchAudioProcessor::firstWithTwoVersions; n <= 9; ++n)
            setParam (("fx" + juce::String (n) + "_engine").toRawUTF8(), 1.0f);

    processor.setPlayConfigDetails (2, 2, 48000.0, 512);
    processor.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    int sample = 0;
    const int warmupBlocks = option ("--blocks").isNotEmpty() ? option ("--blocks").getIntValue() : 220;
    for (int block = 0; block < warmupBlocks; ++block) // default: past one full bar, so the waveform fills in
    {
        for (int i = 0; i < 512; ++i, ++sample)
        {
            const float s = 0.4f * std::sin (2.0f * juce::MathConstants<float>::pi
                                             * 220.0f * (float) sample / 48000.0f);
            audio.setSample (0, i, s);
            audio.setSample (1, i, -s);
        }
        processor.processBlock (audio, midi);
    }

    std::printf ("sequencer step after warmup: %d\n", processor.getCurrentStep());

    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());

    // "--about" renders the credits overlay instead of the main surface.
    std::function<juce::Component* (juce::Component&, const juce::String&)> findByID =
        [&] (juce::Component& root, const juce::String& id) -> juce::Component*
    {
        if (root.getComponentID() == id)
            return &root;
        for (auto* child : root.getChildren())
            if (auto* hit = findByID (*child, id))
                return hit;
        return nullptr;
    };
    // "--effect 7" picks the effect whose knobs show.
    if (auto effect = option ("--effect"); effect.isNotEmpty())
        if (auto* panel = findByID (*editor, "effectPanel"))
        {
            static_cast<EffectPanel*> (panel)->setEffect (effect.getIntValue());
            if (flag ("--more")) // the controls behind the MORE button
                static_cast<juce::Button*> (panel->findChildWithID ("moreControls"))->onClick();
        }
    for (int a = 2; a < argc; ++a)
        if (juce::String (argv[a]) == "--about")
            if (auto* about = findByID (*editor, "aboutOverlay"))
                about->setVisible (true);

    // "--scale 1.5" simulates the user dragging the resize corner.
    for (int a = 2; a < argc - 1; ++a)
        if (juce::String (argv[a]) == "--scale")
            editor->setSize (juce::roundToInt (editor->getWidth()
                                               * juce::String (argv[a + 1]).getDoubleValue()),
                             juce::roundToInt (editor->getHeight()
                                               * juce::String (argv[a + 1]).getDoubleValue()));

    auto snapshot = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);

    auto file = juce::File::getCurrentWorkingDirectory().getChildFile (
        argc > 1 ? argv[1] : "openglitch-ui.png");
    file.deleteFile();
    juce::FileOutputStream stream (file);
    if (! stream.openedOk())
        return 1;

    juce::PNGImageFormat png;
    if (! png.writeImageToStream (snapshot, stream))
        return 1;

    std::printf ("wrote %s (%dx%d)\n", file.getFullPathName().toRawUTF8(),
                 snapshot.getWidth(), snapshot.getHeight());
    return 0;
}
