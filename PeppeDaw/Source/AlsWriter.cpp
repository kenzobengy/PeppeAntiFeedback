#include "AlsWriter.h"
#include <cmath>
#include <map>

using namespace juce;

namespace
{
    struct Ids { int next = 1000; int get() { return next++; } };

    String esc (const String& s) { return s.replace ("&", "&amp;").replace ("\"", "&quot;").replace ("<", "&lt;").replace (">", "&gt;"); }
    String v (const String& tag, const String& value) { return "<" + tag + " Value=\"" + esc (value) + "\" />\n"; }
    String vb (const String& tag, bool b) { return v (tag, b ? "true" : "false"); }

    String param (Ids& ids, const String& tag, double manual, double minV, double maxV)
    {
        String s;
        s << "<" << tag << ">\n" << v ("LomId", "0") << v ("Manual", String (manual, 6))
          << "<MidiControllerRange>\n" << v ("Min", String (minV, 6)) << v ("Max", String (maxV, 6)) << "</MidiControllerRange>\n"
          << "<AutomationTarget Id=\"" << ids.get() << "\">\n" << v ("LockEnvelope", "0") << "</AutomationTarget>\n"
          << "<ModulationTarget Id=\"" << ids.get() << "\">\n" << v ("LockEnvelope", "0") << "</ModulationTarget>\n"
          << "</" << tag << ">\n";
        return s;
    }

    String routing (const String& tag, const String& target, const String& upper, const String& lower)
    {
        String s;
        s << "<" << tag << ">\n" << v ("Target", target) << v ("UpperDisplayString", upper) << v ("LowerDisplayString", lower)
          << "<MpeSettings>\n" << v ("ZoneType", "0") << v ("FirstNoteChannel", "1") << v ("LastNoteChannel", "15") << "</MpeSettings>\n"
          << "</" << tag << ">\n";
        return s;
    }

    String mixer (Ids& ids, double volume, double pan, double tempo, bool master, int sigNum, int sigDen)
    {
        String s;
        s << "<Mixer>\n" << v ("LomId", "0") << v ("LomIdView", "0") << vb ("IsExpanded", true)
          << "<On>\n" << v ("LomId", "0") << v ("Manual", "true") << "<AutomationTarget Id=\"" << ids.get() << "\">\n"
          << v ("LockEnvelope", "0") << "</AutomationTarget>\n" << v ("MidiCCOnOffThresholds", "") << "</On>\n"
          << v ("ModulationSourceCount", "0") << "<ParametersListWrapper LomId=\"0\" />\n" << "<Pointee Id=\"" << ids.get() << "\" />\n"
          << v ("LastSelectedTimeableIndex", "0") << v ("LastSelectedClipEnvelopeIndex", "0")
          << "<LastPresetRef>\n<Value />\n</LastPresetRef>\n<LockedScripts />\n" << vb ("IsFolded", false) << vb ("ShouldShowPresetName", false)
          << v ("UserName", "") << v ("Annotation", "") << "<SourceContext>\n<Value />\n</SourceContext>\n"
          << "<Sends />\n"
          << param (ids, "Speaker", 1, 0, 1)
          << v ("SoloSink", "false") << v ("PanMode", "0")
          << param (ids, "Pan", pan, -1, 1)
          << param (ids, "SplitStereoPanL", -1, -1, 1)
          << param (ids, "SplitStereoPanR", 1, -1, 1)
          << param (ids, "Volume", volume, 0.0003162277571, 1.99526238)
          << v ("ViewStateSesstionTrackWidth", "93")
          << param (ids, "CrossFadeState", 1, 0, 2)
          << "<SendsListWrapper LomId=\"0\" />\n";
        if (master)
        {
            s << param (ids, "Tempo", tempo, 20, 999)
              << "<TimeSignature>\n" << v ("LomId", "0")
              << "<Manual Value=\"" << (sigNum * 99 + (int) std::round (std::log2 ((double) sigDen))) << "\" />\n"
              << "<AutomationTarget Id=\"" << ids.get() << "\">\n" << v ("LockEnvelope", "0") << "</AutomationTarget>\n"
              << "</TimeSignature>\n"
              << param (ids, "GlobalGrooveAmount", 100, 0, 131.25)
              << param (ids, "CrossFade", 0, -1, 1)
              << v ("TempoAutomationViewBottom", "60") << v ("TempoAutomationViewTop", "200");
        }
        s << "</Mixer>\n";
        return s;
    }

    String clipSlots (int n)
    {
        String s;
        s << "<ClipSlotList>\n";
        for (int i = 0; i < n; ++i)
            s << "<ClipSlot Id=\"" << i << "\">\n" << v ("LomId", "0") << "<ClipSlot>\n<Value />\n</ClipSlot>\n"
              << vb ("HasStop", true) << vb ("NeedRefreeze", true) << "</ClipSlot>\n";
        s << "</ClipSlotList>\n";
        return s;
    }

    String audioClip (const String& file, const String& name, int64 lenSamples, double rate, double bpm)
    {
        const double beats = (double) lenSamples / rate * bpm / 60.0;
        const String b = String (beats, 6);
        String s;
        s << "<AudioClip Id=\"0\" Time=\"0\">\n" << v ("LomId", "0") << v ("LomIdView", "0")
          << v ("CurrentStart", "0") << v ("CurrentEnd", b)
          << "<Loop>\n" << v ("LoopStart", "0") << v ("LoopEnd", b) << v ("StartRelative", "0") << vb ("LoopOn", false)
          << v ("OutMarker", b) << v ("HiddenLoopStart", "0") << v ("HiddenLoopEnd", b) << "</Loop>\n"
          << v ("Name", name) << v ("Annotation", "") << v ("Color", "15") << v ("LaunchMode", "0") << v ("LaunchQuantisation", "0")
          << "<TimeSignature>\n<TimeSignatures>\n<RemoteableTimeSignature Id=\"0\">\n" << v ("Numerator", "4") << v ("Denominator", "4")
          << v ("Time", "0") << "</RemoteableTimeSignature>\n</TimeSignatures>\n</TimeSignature>\n"
          << "<Envelopes>\n<Envelopes />\n</Envelopes>\n"
          << "<ScrollerTimePreserver>\n" << v ("LeftTime", "0") << v ("RightTime", b) << "</ScrollerTimePreserver>\n"
          << "<TimeSelection>\n" << v ("AnchorTime", "0") << v ("OtherTime", "0") << "</TimeSelection>\n"
          << vb ("Legato", false) << vb ("Ram", false)
          << "<GrooveSettings>\n" << v ("GrooveId", "-1") << "</GrooveSettings>\n"
          << vb ("Disabled", false) << v ("VelocityAmount", "0")
          << "<FollowActionA>\n" << v ("Type", "4") << v ("Probability", "1") << "</FollowActionA>\n"
          << "<FollowActionB>\n" << v ("Type", "0") << v ("Probability", "0") << "</FollowActionB>\n"
          << v ("FollowActionTime", "4") << v ("FollowActionLinked", "true")
          << "<Grid>\n" << v ("FixedNumerator", "1") << v ("FixedDenominator", "16") << v ("GridIntervalPixel", "20")
          << v ("Ntoles", "2") << vb ("SnapToGrid", true) << vb ("Fixed", false) << "</Grid>\n"
          << "<FreezeStart Value=\"0\" />\n<FreezeEnd Value=\"0\" />\n" << vb ("IsWarped", false) << v ("TakeId", "1")
          << "<SampleRef>\n<FileRef>\n" << vb ("HasRelativePath", true) << v ("RelativePathType", "1")
          << "<RelativePath />\n" << v ("Name", file) << v ("Type", "1") << "<Data />\n" << vb ("RefersToFolder", false)
          << "<SearchHint>\n<PathHint />\n" << v ("FileSize", "0") << v ("Crc", "0") << v ("MaxCrcSize", "0") << vb ("HasExtendedInfo", false)
          << "</SearchHint>\n" << v ("LivePackName", "") << v ("LivePackId", "") << "</FileRef>\n"
          << v ("LastModDate", "0") << "<SourceContext />\n" << v ("SampleUsageHint", "0")
          << v ("DefaultDuration", String (lenSamples)) << v ("DefaultSampleRate", String ((int) rate))
          << "</SampleRef>\n"
          << "<Onsets>\n<UserOnsets />\n" << vb ("HasUserOnsets", false) << "</Onsets>\n"
          << v ("WarpMode", "0") << v ("GranularityTones", "30") << v ("GranularityTexture", "65") << v ("FluctuationTexture", "25")
          << v ("TransientResolution", "6") << vb ("TransientLoopMode", true) << v ("TransientEnvelope", "100") << v ("ComplexProFormants", "100")
          << v ("ComplexProEnvelope", "128") << vb ("Sync", true) << v ("HiQ", "true") << vb ("Fade", true)
          << "<Fades>\n" << v ("FadeInLength", "0") << v ("FadeOutLength", "0") << v ("ClipFadesAreInitialized", "true")
          << v ("CrossfadeInState", "0") << v ("FadeInCurveSkew", "0") << v ("FadeInCurveSlope", "0") << v ("FadeOutCurveSkew", "0")
          << v ("FadeOutCurveSlope", "0") << vb ("IsDefaultFadeIn", true) << vb ("IsDefaultFadeOut", true) << "</Fades>\n"
          << v ("PitchCoarse", "0") << v ("PitchFine", "0") << v ("SampleVolume", "1") << v ("MarkerDensity", "2")
          << v ("AutoWarpTolerance", "4") << "<WarpMarkers>\n"
          << "<WarpMarker Id=\"0\" SecTime=\"0\" BeatTime=\"0\" />\n"
          << "<WarpMarker Id=\"1\" SecTime=\"" << String ((double) lenSamples / rate, 6) << "\" BeatTime=\"" << b << "\" />\n"
          << "</WarpMarkers>\n<SavedWarpMarkersForStretched />\n" << vb ("MarkersGenerated", false) << vb ("IsSongTempoMaster", false)
          << "</AudioClip>\n";
        return s;
    }

    String midiClip (const String& name, const std::vector<AlsWriter::Note>& notes, double lenBeats)
    {
        const String b = String (lenBeats, 6);
        std::map<int, std::vector<const AlsWriter::Note*>> byKey;
        for (auto& n : notes) byKey[n.key].push_back (&n);
        String s;
        s << "<MidiClip Id=\"0\" Time=\"0\">\n" << v ("LomId", "0") << v ("LomIdView", "0")
          << v ("CurrentStart", "0") << v ("CurrentEnd", b)
          << "<Loop>\n" << v ("LoopStart", "0") << v ("LoopEnd", b) << v ("StartRelative", "0") << vb ("LoopOn", false)
          << v ("OutMarker", b) << v ("HiddenLoopStart", "0") << v ("HiddenLoopEnd", b) << "</Loop>\n"
          << v ("Name", name) << v ("Annotation", "") << v ("Color", "20") << v ("LaunchMode", "0") << v ("LaunchQuantisation", "0")
          << "<TimeSignature>\n<TimeSignatures>\n<RemoteableTimeSignature Id=\"0\">\n" << v ("Numerator", "4") << v ("Denominator", "4")
          << v ("Time", "0") << "</RemoteableTimeSignature>\n</TimeSignatures>\n</TimeSignature>\n"
          << "<Envelopes>\n<Envelopes />\n</Envelopes>\n"
          << "<ScrollerTimePreserver>\n" << v ("LeftTime", "0") << v ("RightTime", b) << "</ScrollerTimePreserver>\n"
          << "<TimeSelection>\n" << v ("AnchorTime", "0") << v ("OtherTime", "0") << "</TimeSelection>\n"
          << vb ("Legato", false) << vb ("Ram", false)
          << "<GrooveSettings>\n" << v ("GrooveId", "-1") << "</GrooveSettings>\n"
          << vb ("Disabled", false) << v ("VelocityAmount", "0")
          << "<FollowActionA>\n" << v ("Type", "4") << v ("Probability", "1") << "</FollowActionA>\n"
          << "<FollowActionB>\n" << v ("Type", "0") << v ("Probability", "0") << "</FollowActionB>\n"
          << v ("FollowActionTime", "4") << v ("FollowActionLinked", "true")
          << "<Grid>\n" << v ("FixedNumerator", "1") << v ("FixedDenominator", "16") << v ("GridIntervalPixel", "20")
          << v ("Ntoles", "2") << vb ("SnapToGrid", true) << vb ("Fixed", false) << "</Grid>\n"
          << "<FreezeStart Value=\"0\" />\n<FreezeEnd Value=\"0\" />\n" << vb ("IsWarped", true) << v ("TakeId", "1")
          << "<Notes>\n<KeyTracks>\n";
        int kt = 0;
        for (auto& [key, list] : byKey)
        {
            s << "<KeyTrack Id=\"" << kt++ << "\">\n<Notes>\n";
            for (auto* n : list)
                s << "<MidiNoteEvent Time=\"" << String (n->timeBeats, 6) << "\" Duration=\"" << String (jmax (0.01, n->durBeats), 6)
                  << "\" Velocity=\"" << n->velocity << "\" OffVelocity=\"64\" IsEnabled=\"true\" />\n";
            s << "</Notes>\n" << v ("MidiKey", String (key)) << "</KeyTrack>\n";
        }
        s << "</KeyTracks>\n<PerNoteEventStore>\n<EventLists />\n</PerNoteEventStore>\n<NoteIdGenerator>\n"
          << v ("NextId", String ((int) notes.size() + 1)) << "</NoteIdGenerator>\n</Notes>\n"
          << v ("BankSelectCoarse", "-1") << v ("BankSelectFine", "-1") << v ("ProgramChange", "-1")
          << v ("NoteEditorFoldInZoom", "-1") << v ("NoteEditorFoldInScroll", "0") << v ("NoteEditorFoldOutZoom", "2620")
          << v ("NoteEditorFoldOutScroll", "-1167") << v ("NoteEditorFoldScaleZoom", "-1") << v ("NoteEditorFoldScaleScroll", "0")
          << "<ScaleInformation>\n" << v ("RootNote", "0") << v ("Name", "Major") << "</ScaleInformation>\n"
          << vb ("IsInKey", false) << vb ("ScaleModeEnabled", false)
          << "</MidiClip>\n";
        return s;
    }

    String sequencer (Ids& ids, const String& tag, const String& clips, bool midiSeq = false)
    {
        String s;
        s << "<" << tag << ">\n" << v ("LomId", "0") << v ("LomIdView", "0") << vb ("IsExpanded", true)
          << "<On>\n" << v ("LomId", "0") << v ("Manual", "true") << "<AutomationTarget Id=\"" << ids.get() << "\">\n"
          << v ("LockEnvelope", "0") << "</AutomationTarget>\n" << v ("MidiCCOnOffThresholds", "") << "</On>\n"
          << v ("ModulationSourceCount", "0") << "<ParametersListWrapper LomId=\"0\" />\n" << "<Pointee Id=\"" << ids.get() << "\" />\n"
          << v ("LastSelectedTimeableIndex", "0") << v ("LastSelectedClipEnvelopeIndex", "0")
          << "<LastPresetRef>\n<Value />\n</LastPresetRef>\n<LockedScripts />\n" << vb ("IsFolded", false) << vb ("ShouldShowPresetName", false)
          << v ("UserName", "") << v ("Annotation", "") << "<SourceContext>\n<Value />\n</SourceContext>\n"
          << clipSlots (8)
          << v ("MonitoringEnum", "1")
          << "<" << (midiSeq ? "ClipTimeable" : "Sample") << ">\n<ArrangerAutomation>\n<Events>\n" << clips << "</Events>\n"
          << "<AutomationTransformViewState>\n" << vb ("IsTransformPending", false) << "<TimeAndValueTransforms />\n</AutomationTransformViewState>\n"
          << "</ArrangerAutomation>\n</" << (midiSeq ? "ClipTimeable" : "Sample") << ">\n"
          << "<VolumeModulationTarget Id=\"" << ids.get() << "\">\n" << v ("LockEnvelope", "0") << "</VolumeModulationTarget>\n"
          << "<TranspositionModulationTarget Id=\"" << ids.get() << "\">\n" << v ("LockEnvelope", "0") << "</TranspositionModulationTarget>\n"
          << "<GrainSizeModulationTarget Id=\"" << ids.get() << "\">\n" << v ("LockEnvelope", "0") << "</GrainSizeModulationTarget>\n"
          << "<FluxModulationTarget Id=\"" << ids.get() << "\">\n" << v ("LockEnvelope", "0") << "</FluxModulationTarget>\n"
          << "<SampleOffsetModulationTarget Id=\"" << ids.get() << "\">\n" << v ("LockEnvelope", "0") << "</SampleOffsetModulationTarget>\n"
          << v ("PitchViewScrollPosition", "-1073741824") << v ("SampleOffsetModulationScrollPosition", "-1073741824")
          << "<Recorder>\n" << vb ("IsArmed", false) << v ("TakeCounter", "1") << "</Recorder>\n"
          << "</" << tag << ">\n";
        return s;
    }
}

bool AlsWriter::write (const File& als, const std::vector<TrackInfo>& tracks, double rate, double bpm, int sigNum, int sigDen)
{
    Ids ids;
    String t;
    t << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      << "<Ableton MajorVersion=\"5\" MinorVersion=\"10.0_377\" SchemaChangeCount=\"3\" Creator=\"Ableton Live 10.1.30\" Revision=\"\">\n"
      << "<LiveSet>\n";
    String body;
    body << v ("OverwriteProtectionNumber", "2561") << v ("LomId", "0") << v ("LomIdView", "0") << "<Tracks>\n";

    int trackId = 8;
    for (auto& tr : tracks)
    {
        const double vol = std::pow (10.0, tr.volumeDb / 20.0);
        const double lenBeats = (double) tr.lengthSamples / rate * bpm / 60.0;
        String clip = tr.midi ? midiClip (tr.name, tr.notes, lenBeats) : audioClip (tr.file, tr.name, tr.lengthSamples, rate, bpm);
        const String kind = tr.midi ? "MidiTrack" : "AudioTrack";
        body << "<" << kind << " Id=\"" << trackId++ << "\">\n" << v ("LomId", "0") << v ("LomIdView", "0")
             << vb ("IsContentSelectedInDocument", false) << v ("PreferredContentViewMode", "0")
             << "<TrackDelay>\n" << v ("Value", "0") << vb ("IsValueSampleBased", false) << "</TrackDelay>\n"
             << "<Name>\n" << v ("EffectiveName", tr.name) << v ("UserName", tr.name) << v ("Annotation", "")
             << v ("MemorizedFirstClipName", "") << "</Name>\n"
             << v ("Color", "14") << "<AutomationEnvelopes>\n<Envelopes />\n</AutomationEnvelopes>\n"
             << v ("TrackGroupId", "-1") << vb ("TrackUnfolded", true) << "<DevicesListWrapper LomId=\"0\" />\n"
             << "<ClipSlotsListWrapper LomId=\"0\" />\n" << v ("ViewData", "{}")
             << v ("SavedPlayingSlot", "-1") << v ("SavedPlayingOffset", "0") << vb ("Freeze", false)
             << vb ("NeedArrangerRefreeze", true) << v ("PostProcessFreezeClips", "0")
             << "<DeviceChain>\n"
             << "<AutomationLanes>\n<AutomationLanes>\n<AutomationLane Id=\"0\">\n" << v ("SelectedDevice", "0") << v ("SelectedEnvelope", "0")
             << vb ("IsContentSelectedInDocument", false) << v ("LaneHeight", "68") << "</AutomationLane>\n</AutomationLanes>\n"
             << vb ("AreAdditionalAutomationLanesFolded", false) << "</AutomationLanes>\n"
             << "<ClipEnvelopeChooserViewState>\n" << v ("SelectedDevice", "0") << v ("SelectedEnvelope", "0")
             << vb ("PreferModulationVisible", false) << "</ClipEnvelopeChooserViewState>\n"
             << (tr.midi ? routing ("AudioInputRouting", "AudioIn/External/S0", "Ext. In", "1/2") : routing ("AudioInputRouting", "AudioIn/External/M0", "Ext. In", "1"))
             << routing ("MidiInputRouting", "MidiIn/External.All/-1", "Ext: All Ins", "")
             << routing ("AudioOutputRouting", "AudioOut/Master", "Master", "")
             << routing ("MidiOutputRouting", "MidiOut/None", "None", "")
             << mixer (ids, vol, tr.pan, bpm, false, sigNum, sigDen)
             << sequencer (ids, "MainSequencer", clip, tr.midi)
             << sequencer (ids, "FreezeSequencer", "")
             << "<DeviceChain>\n<Devices />\n<SignalModulations />\n</DeviceChain>\n"
             << "</DeviceChain>\n</" << kind << ">\n";
    }
    body << "</Tracks>\n";

    body << "<MasterTrack>\n" << v ("LomId", "0") << v ("LomIdView", "0") << vb ("IsContentSelectedInDocument", false)
         << v ("PreferredContentViewMode", "0")
         << "<TrackDelay>\n" << v ("Value", "0") << vb ("IsValueSampleBased", false) << "</TrackDelay>\n"
         << "<Name>\n" << v ("EffectiveName", "Master") << v ("UserName", "") << v ("Annotation", "") << v ("MemorizedFirstClipName", "") << "</Name>\n"
         << v ("Color", "-1") << "<AutomationEnvelopes>\n<Envelopes />\n</AutomationEnvelopes>\n" << v ("TrackGroupId", "-1")
         << vb ("TrackUnfolded", false) << "<DevicesListWrapper LomId=\"0\" />\n<ClipSlotsListWrapper LomId=\"0\" />\n" << v ("ViewData", "{}")
         << "<DeviceChain>\n"
         << "<AutomationLanes>\n<AutomationLanes>\n<AutomationLane Id=\"0\">\n" << v ("SelectedDevice", "0") << v ("SelectedEnvelope", "0")
         << vb ("IsContentSelectedInDocument", false) << v ("LaneHeight", "68") << "</AutomationLane>\n</AutomationLanes>\n"
         << vb ("AreAdditionalAutomationLanesFolded", false) << "</AutomationLanes>\n"
         << routing ("AudioInputRouting", "AudioIn/External/S0", "Ext. In", "1/2")
         << routing ("MidiInputRouting", "MidiIn/External.All/-1", "Ext: All Ins", "")
         << routing ("AudioOutputRouting", "AudioOut/External/S0", "Ext. Out", "1/2")
         << routing ("MidiOutputRouting", "MidiOut/None", "None", "")
         << mixer (ids, 1.0, 0.0, bpm, true, sigNum, sigDen)
         << "<DeviceChain>\n<Devices />\n<SignalModulations />\n</DeviceChain>\n"
         << "</DeviceChain>\n</MasterTrack>\n";

    body << "<PreHearTrack>\n" << v ("LomId", "0") << "<Name>\n" << v ("EffectiveName", "Master") << v ("UserName", "") << "</Name>\n"
         << "<DeviceChain>\n" << routing ("AudioOutputRouting", "AudioOut/External/S0", "Ext. Out", "1/2")
         << mixer (ids, 1.0, 0.0, bpm, false, sigNum, sigDen) << "<DeviceChain>\n<Devices />\n<SignalModulations />\n</DeviceChain>\n"
         << "</DeviceChain>\n</PreHearTrack>\n";

    body << "<SendsPre />\n<Scenes>\n";
    for (int i = 0; i < 8; ++i)
        body << "<Scene Id=\"" << i << "\">\n" << v ("FollowAction", "") << v ("Name", "") << v ("Annotation", "") << v ("Color", "-1")
             << v ("Tempo", "120") << vb ("IsTempoEnabled", false) << v ("TimeSignatureId", "201") << vb ("IsTimeSignatureEnabled", false)
             << v ("LomId", "0") << "<ClipSlotsListWrapper LomId=\"0\" />\n</Scene>\n";
    body << "</Scenes>\n"
         << "<Transport>\n" << v ("PhaseNudgeTempo", "10") << vb ("LoopOn", false) << v ("LoopStart", "0") << v ("LoopLength", "16")
         << v ("LoopIsSongStart", "false") << v ("CurrentTime", "0") << vb ("PunchIn", false) << vb ("PunchOut", false)
         << vb ("MetronomeTickDuration", false) << vb ("DrawMode", false) << "</Transport>\n"
         << v ("GlobalQuantisation", "4") << v ("AutoQuantisation", "0") << "<Grid>\n" << v ("FixedNumerator", "1") << v ("FixedDenominator", "16")
         << v ("GridIntervalPixel", "20") << v ("Ntoles", "2") << vb ("SnapToGrid", true) << vb ("Fixed", false) << "</Grid>\n"
         << v ("ViewStateExtendedClipProperties", "false") << vb ("IsContentSplitterOpen", true) << vb ("IsExpressionSplitterOpen", true)
         << "<Locators>\n<Locators />\n</Locators>\n" << "<DetailClipKeyMidis />\n" << "<TracksListWrapper LomId=\"0\" />\n"
         << "<VisibleTracksListWrapper LomId=\"0\" />\n<ReturnTracksListWrapper LomId=\"0\" />\n<ScenesListWrapper LomId=\"0\" />\n<CuePointsListWrapper LomId=\"0\" />\n"
         << v ("ChooserBar", "0") << v ("Annotation", "") << vb ("SoloOrPflSavedValue", true) << vb ("SoloInPlace", true)
         << v ("CrossfadeCurve", "2") << v ("LatencyCompensation", "2") << v ("HighlightedTrackIndex", "0")
         << "<GroovePool>\n" << v ("LomId", "0") << "<Grooves />\n</GroovePool>\n"
         << vb ("AutomationMode", false) << vb ("SnapAutomationToGrid", true) << vb ("ArrangementOverdub", false)
         << v ("ColorSequenceIndex", "0") << v ("AutoColorPickerForPlayerAndGroupTracks", "") << v ("AutoColorPickerForReturnAndMasterTracks", "")
         << v ("ViewData", "{}") << vb ("MidiFoldIn", false) << vb ("MidiFoldMode", false) << vb ("MultiClipFocusMode", false)
         << vb ("MultiClipLoopBarHeight", false) << vb ("MidiPrelisten", false) << "<LinkedTrackGroups />\n"
         << v ("AccidentalSpellingPreference", "3") << vb ("PreferFlatRootNote", false) << vb ("UseWarperLegacyHiQMode", false)
         << "<VideoWindowRect Top=\"-2147483648\" Left=\"-2147483648\" Bottom=\"-2147483648\" Right=\"-2147483648\" />\n"
         << vb ("ShowVideoWindow", true) << v ("TrackHeaderWidth", "93") << vb ("ViewStateArrangerHasDetail", true)
         << vb ("ViewStateSessionHasDetail", true) << vb ("ViewStateDetailIsSample", true) << "<ViewStates>\n"
         << v ("SessionIO", "1") << v ("SessionSends", "1") << v ("SessionReturns", "1") << v ("SessionMixer", "1")
         << v ("SessionTrackDelay", "0") << v ("SessionCrossFade", "0") << v ("SessionShowOverView", "0")
         << v ("ArrangerIO", "1") << v ("ArrangerReturns", "1") << v ("ArrangerMixer", "1") << v ("ArrangerTrackDelay", "0")
         << v ("ArrangerShowOverView", "1") << "</ViewStates>\n";

    t << v ("NextPointeeId", String (ids.next + 10)) << body << "</LiveSet>\n</Ableton>\n";

    // il .als e un XML compresso con gzip
    als.deleteFile();
    FileOutputStream fo (als);
    if (! fo.openedOk()) return false;
    {
        GZIPCompressorOutputStream gz (fo, 9, GZIPCompressorOutputStream::windowBitsGZIP);
        gz.writeText (t, false, false, nullptr);
        gz.flush();
    }
    return true;
}
