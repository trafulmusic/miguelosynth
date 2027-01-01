# Corrections to the downloaded copy of JUCE 9.0.7, until a release brings them: on updating JUCE, remove them. Only the last two have to
# stay: they are no corrections but additions. Without them VST3 hosts have one value of automation per block, and some of them take
# Bypass in a song of version 1.0 for another control.
# All but the last eighteen are JUCE's own, from its develop branch; the numbers are the commits.
# The code around them is that of JUCE, copyright (c) Raw Material Software Limited, under the AGPLv3, and that of Apple's
# Audio Unit SDK, under the Apache License 2.0.
# For a copy of your own: cmake -Djuce_SOURCE_DIR=/path/to/JUCE -P cmake/patch-juce.cmake

function (correct file before after)
    set (file "${juce_SOURCE_DIR}/modules/${file}")
    file (READ "${file}" code)
    string (REPLACE "\r\n" "\n" code "${code}")
    string (FIND "${code}" "${after}" done)
    if (done EQUAL -1)
        string (REPLACE "${before}" "${after}" corrected "${code}")
        if (corrected STREQUAL code)
            message (FATAL_ERROR "Not as in JUCE 9.0.7, or corrected by an older cmake/patch-juce.cmake: ${file}\n"
                                 "If it is the downloaded copy, start again with an empty build folder.")
        endif()
        file (WRITE "${file}" "${corrected}")
    endif()
endfunction()

# a328c02: a host or another plug-in can switch the whole process to decimal commas. Numbers in sessions and presets
# keep their point.
correct (juce_core/text/juce_String.cpp
         "std::ostream o (this);"
         "std::ostream o (this);\n                o.imbue (std::locale::classic());")
correct (juce_core/text/juce_String.h
         "std::stringstream ss;"
         "std::stringstream ss;\n        ss.imbue (std::locale::classic());")

# 4ada61d: submenus stay open in hosts that run plug-ins in another process.
correct (juce_gui_basics/menus/juce_PopupMenu.cpp
         "isForegroundOrEmbeddedProcess (componentAttachedTo)"
         "isForegroundOrEmbeddedProcess (options.getTopLevelTargetComponent())")

# d1b504a: on Linux all menus stay open in hosts that keep the keyboard to themselves.
correct (juce_gui_basics/detail/juce_WindowingHelpers.h
         "#if JUCE_WINDOWS\n     static bool isEmbeddedInForegroundProcess"
         "#if JUCE_WINDOWS || JUCE_LINUX || JUCE_BSD\n     static bool isEmbeddedInForegroundProcess")
correct (juce_gui_basics/native/juce_XWindowSystem_linux.h
         "bool isFocused (::Window) const;"
         "bool isFocused (::Window) const;\n    bool isWindowOfFocusedClient (::Window) const;")
correct (juce_gui_basics/native/juce_XWindowSystem_linux.cpp
[[::Window XWindowSystem::getFocusWindow (::Window windowH) const
]]
[[// Processes are compared through _NET_WM_PID, which most toolkits set. Without it, only the
// top-level window that contains windowH counts.
bool XWindowSystem::isWindowOfFocusedClient (::Window windowH) const
{
    jassert (windowH != 0);

    int revert = 0;
    Window focusedWindow = 0;
    XWindowSystemUtilities::ScopedXLock xLock;
    X11Symbols::getInstance()->xGetInputFocus (display, &focusedWindow, &revert);

    if (focusedWindow == None || focusedWindow == PointerRoot)
        return false;

    const auto topLevel = findTopLevelClientWindowOf (windowH);
    const auto focusedTopLevel = findTopLevelClientWindowOf (focusedWindow);

    if (topLevel == focusedTopLevel)
        return true;

    const auto getPid = [this] (::Window w) -> std::optional<unsigned long>
    {
        XWindowSystemUtilities::GetXProperty prop (display, w, atoms.pid, 0, 1, false, XA_CARDINAL);

        if (! prop.success || prop.actualFormat != 32 || prop.numItems != 1 || prop.data == nullptr)
            return {};

        unsigned long pid = 0;
        memcpy (&pid, prop.data, sizeof (unsigned long));
        return pid;
    };

    const auto pid = getPid (topLevel);
    return pid.has_value() && pid == getPid (focusedTopLevel);
}

::Window XWindowSystem::getFocusWindow (::Window windowH) const
]])
correct (juce_gui_basics/native/juce_Windowing_linux.cpp
[[JUCE_API void JUCE_CALLTYPE Process::hide()                   {}
]]
[[JUCE_API void JUCE_CALLTYPE Process::hide()                   {}

// A component embedded in another process's window, such as a plug-in editor hosted out of process,
// is in the foreground when that process has the input focus, even though this process may never
// receive it.
bool detail::WindowingHelpers::isEmbeddedInForegroundProcess (Component* c)
{
    if (c == nullptr)
        return false;

    auto* peer = c->getPeer();

    if (peer == nullptr)
        return true;

    auto* linuxPeer = dynamic_cast<LinuxComponentPeer*> (peer);

    if (linuxPeer == nullptr || linuxPeer->getParentWindow() == 0)
        return false;

    return XWindowSystem::getInstance()->isWindowOfFocusedClient (linuxPeer->getParentWindow());
}
]])

# 797fc3e: on Linux a callback that another one has just removed is not called any more.
correct (juce_events/native/juce_Messaging_linux.cpp
[[        for (auto& fn : callbackStorage)
            (*fn)();
]]
[[        for (auto& weak : callbackStorage)
            if (auto strong = weak.lock())
                (*strong)();
]])
correct (juce_events/native/juce_Messaging_linux.cpp
         "std::vector<SharedCallback>"
         "std::vector<std::weak_ptr<std::function<void()>>>")

# a49fd5a: on Windows with a scaling of 125 or 150 % the window of the standalone app does not grow by itself.
correct (juce_gui_basics/native/juce_Windowing_windows.cpp
         "return scaled.withPosition (SH::convertLogicalScreenPointToPhysical (bounds.getPosition().toFloat())).toNearestInt();"
         "return scaled.withZeroOrigin()
                         .getLargestIntegerWithin()
                         .withPosition (SH::convertLogicalScreenPointToPhysical (bounds.getPosition().toFloat()).roundToInt());")

# 7ea48e3: when headphones or an interface are unplugged, there can be a moment without any channels. The standalone app crashed
# then on Intel Macs, and went on with a much larger buffer on Apple Silicon.
correct (juce_audio_devices/native/juce_CoreAudio_mac.cpp
[[        const auto numSamples = (int) std::invoke ([&]
        {
            const auto& buffer = inInputData->mNumberBuffers > 0 ? inInputData->mBuffers[0]
                                                                 : outOutputData->mBuffers[0];

            return (size_t) buffer.mDataByteSize / (size_t) buffer.mNumberChannels / sizeof (float);
        });
]]
[[        const auto numSamplesIn = [] (const AudioBufferList* buffers)
        {
            for (UInt32 i = 0; i < buffers->mNumberBuffers; ++i)
                if (const auto& buffer = buffers->mBuffers[i]; buffer.mNumberChannels > 0)
                    return (int) (buffer.mDataByteSize / buffer.mNumberChannels / sizeof (float));

            return 0;
        };
        const auto numSamples = std::max (numSamplesIn (inInputData), numSamplesIn (outOutputData));

        if (numSamples == 0)
            return;
]])

# Ours: a menu that has had the keyboard closes once it is lost, that is when the user clicks elsewhere. If a host takes
# it back right after the click that opened the menu, the menu has never had it.
correct (juce_gui_basics/menus/juce_PopupMenu.cpp
         "hasAnyJuceCompHadFocus = true;"
         "hasAnyJuceCompHadFocus = Time::getMillisecondCounter() > windowCreationTime + 400;")

# Ours: a click on an item of a submenu closed the menu, and hit what was under it, if the window manager moves the
# keyboard with every click. JUCE spares only the menu under the mouse, not the one that opened it.
correct (juce_gui_basics/menus/juce_PopupMenu.cpp
         "doesAnyJuceCompHaveFocus() && ! reallyContained"
         "doesAnyJuceCompHaveFocus() && ! isOverAny")

# Ours: the window of the LV2 version told the host that its size is fixed, so that hosts such as Ardour did not follow
# when the user chose another one, and showed only a part of it. Now they do, and the plug-in fills the window they give.
correct (juce_audio_plugin_client/juce_audio_plugin_client_LV2.cpp
         "addToDesktop (desktopFlags, parent);"
         "addToDesktop (desktopFlags | (editor->isResizable() ? ComponentPeer::windowIsResizable : 0), parent);")
correct (juce_audio_plugin_client/juce_audio_plugin_client_LV2.cpp
[[    void parentSizeChanged() override
]]
[[    void resized() override
    {
        if (editor == nullptr || resizingChild || ! editor->isResizable())
            return;

        const ScopedValueSetter scope (resizingChild, true);
        editor->setBoundsConstrained (getLocalBounds());
    }

    void parentSizeChanged() override
]])

# Ours: JUCE draws a window whenever the display refreshes. Windows cannot wait for that in a remote session, with the
# display switched off or in Wine: the window stayed blank, and closing it blocked the host for good. Now it goes on after
# 15 ms. JUCE's next version has all of this rewritten.
correct (juce_gui_basics/native/juce_VBlank_windows.cpp
         "if (output->WaitForVBlank() == S_OK)"
         "if (output->WaitForVBlank() == S_OK || (sleep (15), true))")
correct (juce_gui_basics/native/juce_VBlank_windows.cpp
         "< 1.0)\n                    sleep (1);"
         "< 1.0)\n                    sleep (15);")

# Ours: hosts ask an Audio Unit for the name of its preset on a thread of their own, above all where macOS runs it in a process
# of its own, as for Logic on Apple Silicon. Whenever it changed at that moment, the plug-in crashed.
set (sdk juce_audio_plugin_client/AU/AudioUnitSDK)
correct (${sdk}/AUBase.h
         "AUPreset mCurrentPreset{ -1, nullptr };"
         "AUPreset mCurrentPreset{ -1, nullptr };\n\tstd::mutex mCurrentPresetMutex;")
correct (${sdk}/AUBase.cpp
         "*static_cast<AUPreset*>(outData) = mCurrentPreset;"
         "const std::lock_guard<std::mutex> lock(mCurrentPresetMutex);\n\t\t*static_cast<AUPreset*>(outData) = mCurrentPreset;")
correct (${sdk}/AUBase.cpp
         "CFDictionarySetValue(*dict, kNameString, mCurrentPreset.presetName);"
         "{\n\t\tconst std::lock_guard<std::mutex> lock(mCurrentPresetMutex);\n\t\tCFDictionarySetValue(*dict, kNameString, mCurrentPreset.presetName);\n\t}")
correct (${sdk}/AUBase.cpp
[[	if (mCurrentPreset.presetName != nullptr) {
		CFRelease(mCurrentPreset.presetName);
	}
	if ((name != nullptr) && (CFGetTypeID(name) == CFStringGetTypeID())) {
		mCurrentPreset.presetName = name;
		mCurrentPreset.presetNumber = -1;
	} else { // no name entry make the default one
		mCurrentPreset.presetName = kUntitledString;
		mCurrentPreset.presetNumber = -1;
	}

	CFRetain(mCurrentPreset.presetName);
]]
[[	const bool hasName = (name != nullptr) && (CFGetTypeID(name) == CFStringGetTypeID());
	NewCustomPresetSet({ -1, hasName ? name : kUntitledString });
]])
correct (${sdk}/AUBase.cpp
         "CFRelease(mCurrentPreset.presetName);\n\tmCurrentPreset = in"
         "const std::lock_guard<std::mutex> lock(mCurrentPresetMutex);\n\tCFRelease(mCurrentPreset.presetName);\n\tmCurrentPreset = in")

# Ours: once the headphones or the interface were unplugged, the standalone app fell silent for good, unless the user had chosen
# something in its options. JUCE looked for the device that is gone and then gave up. Now it goes on with that of the system.
correct (juce_audio_devices/audio_io/juce_AudioDeviceManager.cpp
         "initialiseDefault (preferredDeviceName, &currentSetup);"
         "initialiseDefault (preferredDeviceName, nullptr);")

# Ours: on a Mac a window that had become smaller was drawn again and again, in hosts that show something of their own below or
# beside the plug-in. JUCE kept asking for the areas that the window no longer has.
correct (juce_gui_basics/native/juce_NSViewComponentPeer_mac.mm
         "callVBlankListeners (timestampSec);\n        setNeedsDisplayRectangles();"
         "callVBlankListeners (timestampSec);\n        deferredRepaints.clipTo (convertToRectFloat ([view bounds]));\n        setNeedsDisplayRectangles();")

# Ours: on a Mac a menu inside the window stayed open when the user clicked into another window of the host. JUCE closes only
# menus with a window of their own. If a host takes the keyboard back right after the click that opened the menu, it stays.
correct (juce_gui_basics/native/juce_NSViewComponentPeer_mac.mm
         "sendModalInputAttemptIfBlocked (KeyWindowChanged::yes);"
[[sendModalInputAttemptIfBlocked (KeyWindowChanged::yes);

        if (auto* modal = Component::getCurrentlyModalComponent(); modal != nullptr && component.isParentOf (modal)
             && (Time::getCurrentTime() - Desktop::getInstance().getMainMouseSource().getLastMouseDownTime()).inMilliseconds() > 400)
            modal->inputAttemptWhenModal();]])

# Ours: on a Mac all messages arrive on the main thread, but JUCE took the one that opened the first plug-in for the thread that
# gets them. In a host that opens plug-ins in the background no menu or question closed, and its main thread ran at 100 %.
correct (juce_events/native/juce_MessageQueue_mac.h
         "for (int i = 4; --i >= 0;)"
         "if (auto* manager = MessageManager::getInstanceWithoutCreating())\n            manager->setCurrentThreadAsMessageThread();\n\n        for (int i = 4; --i >= 0;)")

# Ours: a MIDI keyboard that was unplugged while the standalone app ran stayed silent when it came back, though it was still ticked in
# the options. JUCE kept the dead connection and took it for an open one. Now it lets go of it and connects the keyboard again. On Macs
# it concerned the ports of other programs, as macOS only marks a keyboard as absent.
correct (juce_audio_devices/audio_io/juce_AudioDeviceManager.cpp
         "    openLastRequestedMidiDevices (midiDeviceInfosFromXml, defaultMidiOutputDeviceInfo);"
[[    const auto available = MidiInput::getAvailableDevices();

    for (auto& input : std::exchange (enabledMidiInputs, {}))
    {
        if (available.contains (input->getDeviceInfo()))
            enabledMidiInputs.push_back (std::move (input));
        else
            midiDeviceInfosFromXml.addIfNotAlreadyThere (input->getDeviceInfo());
    }

    openLastRequestedMidiDevices (midiDeviceInfosFromXml, defaultMidiOutputDeviceInfo);]])

# Ours: a MIDI keyboard that the user had switched off in the options of the standalone app came back on as soon as another device came
# or went and, if it had ever been in another USB socket, with the next start, too. JUCE still had it among those to open, under this
# identifier or an older one.
correct (juce_audio_devices/audio_io/juce_AudioDeviceManager.cpp
         "auto removePredicate"
[[for (const auto& input : enabledMidiInputs)
                if (input->getIdentifier() == identifier)
                    midiDeviceInfosFromXml.removeIf ([&] (const auto& d) { return d.identifier == identifier || d.name == input->getName(); });

            auto removePredicate]])

# Ours: the standalone app forgot a ticked MIDI keyboard once it was started without it, or while another program held its port.
set (devices juce_audio_devices/audio_io/juce_AudioDeviceManager.cpp)
correct (${devices}
         "    error = setAudioDeviceSetup (setup, true);"
[[    for (auto* c : xml.getChildWithTagNameIterator ("MIDIINPUT"))
        midiDeviceInfosFromXml.addIfNotAlreadyThere ({ c->getStringAttribute ("name"), c->getStringAttribute ("identifier") });

    error = setAudioDeviceSetup (setup, true);]])
correct (${devices}
[[        auto availableMidiDevices = MidiInput::getAvailableDevices();

        for (auto& d : midiDeviceInfosFromXml)
        {
            if (! availableMidiDevices.contains (d))]]
[[        for (auto& d : midiDeviceInfosFromXml)
        {
            if (! isMidiInputDeviceEnabled (d.identifier))]])

# Ours: after one moment without its audio output the standalone app stayed silent at every later start, or had forgotten the
# interface that the user had chosen, if a MIDI keyboard was ticked in its options: opening the keyboard saved the device of that
# moment as if it had been chosen. Now that saves only the keyboard, and an output that comes back is taken at once. Windows has
# several lists of devices, and each hears of a change on its own. They are all read again first, or JUCE would find the lost
# device in another list and open it in exclusive mode.
correct (${devices}
         "            closeAudioDevice();\n\n            if (auto e = createStateXml())"
         "            closeAudioDevice();\n            for (auto* type : availableDeviceTypes) type->scanForDevices();\n\n            if (auto e = createStateXml())")
correct (${devices}
[[        updateCurrentSetup();
    }

    sendChangeMessage();
}

void AudioDeviceManager::midiDeviceListChanged()]]
[[        updateCurrentSetup();
    }
    else
    {
        for (auto* type : availableDeviceTypes) type->scanForDevices();

        if (auto e = createStateXml())
            initialiseFromXML (*e, true, preferredDeviceName, nullptr);
        else
            initialiseDefault (preferredDeviceName, nullptr);
    }

    sendChangeMessage();
}

void AudioDeviceManager::midiDeviceListChanged()]])
correct (${devices}
         "if (error.isNotEmpty() && selectDefaultDeviceOnFailure)"
         "if ((error.isNotEmpty() || currentAudioDevice == nullptr) && selectDefaultDeviceOnFailure)")
correct (${devices}
[[        updateXml();
        sendChangeMessage();
    }
}

bool AudioDeviceManager::isMidiInputDeviceEnabled]]
[[        const auto before = createStateXml();
        updateXml();

        if (before != nullptr)
        {
            for (const auto* name : { "deviceType", "audioOutputDeviceName", "audioInputDeviceName", "audioDeviceRate", "audioDeviceBufferSize", "audioDeviceInChans", "audioDeviceOutChans" })
            {
                lastExplicitSettings->removeAttribute (name);

                if (before->hasAttribute (name))
                    lastExplicitSettings->setAttribute (name, before->getStringAttribute (name));
            }
        }

        sendChangeMessage();
    }
}

bool AudioDeviceManager::isMidiInputDeviceEnabled]])

# Ours: under Wayland, GNOME did not let anybody drop files onto the window of the standalone app. It speaks version 5 of the
# protocol whatever a window announces, and JUCE wanted no more than 3, though the messages that it needs are the same.
correct (juce_gui_basics/native/juce_DragAndDrop_linux.cpp
         "if (dndCurrentVersion < 3 || dndCurrentVersion > XWindowSystemUtilities::Atoms::DndVersion)"
         "if (dndCurrentVersion < 3)")

# Ours: Import and Export opened no window in hosts that bring libraries of their own along, such as the Ardour from ardour.org: the
# system's program for that window got these old libraries, too, and did not start.
set (dialogs juce_gui_basics/native/juce_FileChooser_linux.cpp)
correct (${dialogs} [[args.add ("zenity");]]  [[args.addArray (StringArray { "env", "-u", "LD_LIBRARY_PATH", "zenity" });]])
correct (${dialogs} [[args.add ("kdialog");]] [[args.addArray (StringArray { "env", "-u", "LD_LIBRARY_PATH", "kdialog" });]])
correct (${dialogs} [[process.start ("zenity --version");]] [[process.start ("env -u LD_LIBRARY_PATH zenity --version");]])

# Ours: on Linux, pulling an edge of the standalone app's window cut off a part of it, and on X11 the window went on following the
# mouse. JUCE draws that edge and hands the drag to the window manager, but never hears that the button was released. Now it pulls
# the edges itself, except the left and the top one, where its own way loses track of the window.
correct (juce_gui_basics/native/juce_Windowing_linux.cpp
         "if ((getStyleFlags() & windowIsResizable) != 0)\n            XWindowSystem::getInstance()->startHostManagedResize"
         "if ((getStyleFlags() & windowIsResizable) != 0\n            && ((getStyleFlags() & windowHasTitleBar) != 0 || zone.isDraggingLeftEdge() || zone.isDraggingTopEdge()))\n            XWindowSystem::getInstance()->startHostManagedResize")
correct (juce_gui_basics/native/juce_XWindowSystem_linux.cpp
[[                                           unalignedPointerCast<XEvent*> (&clientMsg));
}
]]
[[                                           unalignedPointerCast<XEvent*> (&clientMsg));

    ModifierKeys::currentModifiers = ModifierKeys::getCurrentModifiers().withoutMouseButtons();
}
]])

# Ours: a VST3 host sends automation as points with their times, and JUCE passes on only the last one of a block. Now the plug-in gets
# them all, see src/plugin/HostAutomation.h.
correct (juce_audio_processors_headless/utilities/juce_VST3ClientExtensions.h
[[    virtual void setIHostApplication  (Steinberg::FUnknown*) {}
]]
[[    virtual void setIHostApplication  (Steinberg::FUnknown*) {}

    /** Called on the audio thread for every point of the host's automation, in the host's order. The parameter
        takes the last one of the block for which this returns true, and then processBlock() is called.
    */
    virtual bool parameterPoint (int /*parameterIndex*/, int /*sampleOffset*/, float /*value0to1*/) { return true; }
    #define JUCE_VST3_PARAMETER_POINTS 1
]])
correct (juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp
[[                    if (auto* param = comPluginInstance->getParamForVSTParamID (vstParamID))
                        setValueAndNotifyIfChanged (*param, (float) change->value);
]]
[[                    if (auto* param = comPluginInstance->getParamForVSTParamID (vstParamID))
                    {
                        auto value = makeOptional ((float) change->value);

                        if (auto* extensions = pluginInstance->getVST3ClientExtensions())
                        {
                            value = nullopt;

                            for (Steinberg::int32 p = 0; p < numPoints; ++p)
                                if (const auto point = getPointFromQueue (paramQueue, p))
                                    if (extensions->parameterPoint (param->getParameterIndex(), point->offsetSamples, (float) point->value))
                                        value = (float) point->value;
                        }

                        if (value.hasValue())
                            setValueAndNotifyIfChanged (*param, *value);
                    }
]])

# Ours: some hosts, such as Ardour, know the parameters of a VST3 by their places in the list, not by their identifiers. JUCE puts Bypass
# and the program after those of the plug-in, so each new one would move them. Now the new ones follow after these two, see
# src/plugin/Vst3Programs.h.
correct (juce_audio_processors_headless/utilities/juce_VST3ClientExtensions.h
[[    virtual void setIComponentHandler (Steinberg::FUnknown*) {}
]]
[[    virtual void setIComponentHandler (Steinberg::FUnknown*) {}

    /** How many parameters the plug-in had in its first version. In the list of the host the later ones
        come after those of the wrapper, so that all the others stay where they were.
    */
    virtual int getNumFirstParameters() const { return 1 << 30; }
    #define JUCE_VST3_FIRST_PARAMETERS 1
]])
set (vst3 juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp)
correct (${vst3}
[[                for (int i = 0; i < n; ++i)
                {
                    auto vstParamID = audioProcessor->getVSTParamIDForIndex (i);
]]
[[                const auto numOwn = pluginInstance->getParameters().size();
                const auto* extensions = pluginInstance->getVST3ClientExtensions();
                const auto numFirst = extensions != nullptr ? jmin (numOwn, extensions->getNumFirstParameters()) : numOwn;

                const auto addParameters = [&] (int from, int to)
                {
                for (int i = from; i < to; ++i)
                {
                    auto vstParamID = audioProcessor->getVSTParamIDForIndex (i);
]])
correct (${vst3}
[[                                                        (vstParamID == audioProcessor->getBypassParamID())));
                }
]]
[[                                                        (vstParamID == audioProcessor->getBypassParamID())));
                }
                };

                addParameters (0, numFirst);
                addParameters (numOwn, n);
]])
correct (${vst3}
[[                    parameters.addParameter (new ProgramChangeParameter (*pluginInstance, audioProcessor->getProgramParamID()));
                }
]]
[[                    parameters.addParameter (new ProgramChangeParameter (*pluginInstance, audioProcessor->getProgramParamID()));
                }

                addParameters (numFirst, numOwn);
]])
