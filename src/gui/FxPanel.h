// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — arpeggiator and effects: tabs with on/off lamps on the left, one page at a time.
#pragma once

#include "Panels.h"

namespace miguelo
{

class FxPanel : public Panel
{
public:
    enum Page { Arp, Distort, Phase, Choir, Tone, Room, Echo, Squash, NumPages };

    explicit FxPanel (GuiContext&);
    ~FxPanel() override;
    void showPage (int);
    int getPage() const { return current; }
    juce::Component& getTab (int page);
    /** What can be modulated on a page. */
    static ModDest getDestination (int page);
    /** A dot on the tab. */
    void showModulated (int page, bool);
    void advance (const Telemetry&);
    void paint (juce::Graphics&) override;

private:
    class Tab;
    class StepGrid;
    std::array<std::unique_ptr<Tab>, NumPages> tabs;
    std::array<std::unique_ptr<Panel>, NumPages> pages;
    std::unique_ptr<StepGrid> steps;
    int current = 0;
};

} // namespace miguelo
