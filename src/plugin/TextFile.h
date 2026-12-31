// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — reading and writing a file without ever losing what was there.
#pragma once

#include <juce_core/juce_core.h>

namespace miguelo
{

/** Replaces the file as a whole or not at all: the old one goes when the new text is on the disk.
    JUCE's File::replaceWithText does not notice that the disk is full, and leaves half a file. */
inline juce::Result writeTextFile (const juce::File& wanted, const juce::String& text)
{
    const auto file = wanted.getLinkedTarget(); // a link stays a link
    if (const auto r = file.getParentDirectory().createDirectory(); r.failed()) return r;

    const auto size = text.getNumBytesAsUTF8();
    const juce::TemporaryFile temporary (file, juce::TemporaryFile::useHiddenFile);
    bool isWritten = false;
    if (juce::FileOutputStream out (temporary.getFile()); out.openedOk() && out.write (text.toRawUTF8(), size))
    {
        if (file.exists()) out.flush(); // waits for the disk. Many new files at once would take long, and there is nothing to lose
        isWritten = out.getStatus().wasOk();
    }
    // The stream does not tell about every failure, the size does
    if (! isWritten || temporary.getFile().getSize() != (juce::int64) size || ! temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Could not write " + file.getFullPathName() + ". Is the disk full?");
    return juce::Result::ok();
}

/** Reads a JSON object that is going to be changed and written again. Without a file, `json` is void. Fails if there is one that
    cannot be read: whoever wrote it then would lose what it holds. A damaged one goes aside, for its owner may still want it,
    and counts as none. */
inline juce::Result readJsonFile (const juce::File& wanted, juce::var& json)
{
    json = juce::var();
    const auto file = wanted.getLinkedTarget();
    if (! file.exists()) return juce::Result::ok();

    if (juce::MemoryBlock data; file.loadFileAsData (data))
    {
        json = juce::JSON::parse (juce::String::createStringFromData (data.getData(), (int) data.getSize())); // editors may put a byte order mark at its start
        if (json.getDynamicObject() != nullptr) return juce::Result::ok();

        json = juce::var();
        const auto aside = file.getSiblingFile (file.getFileNameWithoutExtension() + " (damaged)" + file.getFileExtension()).getNonexistentSibling();
        if (data.isEmpty() || file.moveFileTo (aside)) return juce::Result::ok();
    }
    return juce::Result::fail ("Could not read " + file.getFileName() + ". Is another program using it?"); // with its path, the window would cut this off
}

} // namespace miguelo
