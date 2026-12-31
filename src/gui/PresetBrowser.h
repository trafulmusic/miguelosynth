// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — preset browser: banks, categories, search, list, and everything one can do with a preset.
#pragma once

#include "components/Controls.h"

namespace miguelo
{

class PresetBrowser : public juce::Component,
                      private juce::ListBoxModel,
                      private juce::ChangeListener
{
public:
    PresetBrowser (GuiContext&, std::function<void()> onClose);
    ~PresetBrowser() override;

    void refresh();                 // re-reads the list, keeps filter and selection
    void step (int direction);      // to the next (1) or previous (-1) preset of what the list shows
    void askToSave();               // name / bank / category form
    void copyCurrent();
    void pasteAsCurrent();
    void chooseWhatToImport (bool wholeFolder);
    void importFiles (const juce::StringArray& paths);
    void exportCurrent();
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class CategoryList;
    class SaveForm;
    class Star;

    int getNumRows() override { return (int) visible.size(); }
    juce::String getNameForRow (int row) override; // for screen readers
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    juce::Component* refreshComponentForRow (int row, bool selected, juce::Component* existing) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void selectedRowsChanged (int row) override;
    void deleteKeyPressed (int) override;
    void listWasScrolled() override { finishRenaming (true); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }

    /** What the bank selector offers: everything, those with a star, the factory's, the user's single presets, or one bank. */
    struct Bank
    {
        enum Kind { All, Favourites, Factory, Own, Named } kind = All;
        juce::String name;
        bool contains (const PresetInfo&) const;
        bool operator== (const Bank&) const = default;
    };
    struct Filter
    {
        Bank bank;
        juce::String category, text;
        bool operator== (const Filter&) const = default;
    };

    void applyFilter();
    void selectBank (const Bank&);
    void showRowMenu (int index);
    void showImportMenu();
    void exportList();
    void showDeleteMenu();
    void confirmDeletion (int index);
    void confirmBankDeletion (const juce::String& name);
    void pasteAt (int index, bool replace);
    void ask (const juce::String& title, const juce::String& question, const juce::String& yes, std::function<void (PresetManager&)>);
    bool setFavourite (int index, bool); // says so if that is not possible
    bool isFavourite (int index) const;
    void toggleFavourite();
    void leaveFavourites();
    int getCurrentRow() const;      // -1 = the current preset is not in what the list shows
    void startRenaming (int index);
    void placeRenamer();
    void finishRenaming (bool accept);
    bool canChange (int index) const;   // it is one of the user's
    void report (const juce::Result&, const juce::String& success);

    static constexpr int kStarWidth = 30, kNumberWidth = 32;

    GuiContext& context;
    std::function<void()> close;
    std::vector<int> visible;       // preset indices that pass the filter
    std::vector<PresetInfo> leaving; // have lost their star among the favourites, and stay until the list is another one
    int lastCurrent = -2;           // the preset that was the current one when the list was made
    std::vector<Bank> banks;        // in the order of the selector
    Bank bank;
    juce::String category;          // empty = all
    Filter shown;                   // what the list was made with
    std::unique_ptr<CategoryList> categories;
    std::unique_ptr<SaveForm> form;
    /** Knows whether a bank came from its menu or from the arrow keys. */
    struct BankSelector : juce::ComboBox
    {
        bool keyPressed (const juce::KeyPress& k) override { isFromMenu = false; return ComboBox::keyPressed (k); }
        void showPopup() override { isFromMenu = true; ComboBox::showPopup(); }
        bool isFromMenu = false;
    };
    BankSelector bankSelector;
    /** Leaves the up and down keys to the list. */
    struct SearchField : juce::TextEditor
    {
        bool keyPressed (const juce::KeyPress& k) override { return ! k.isKeyCode (juce::KeyPress::upKey) && ! k.isKeyCode (juce::KeyPress::downKey) && TextEditor::keyPressed (k); }
    };
    SearchField search;
    juce::ListBox list { {}, this };
    juce::TextEditor renamer;       // over the name in the list
    std::optional<PresetInfo> renamed;
    TinyButton closeButton { "Close" }, saveButton { "Save as..." }, initButton { "Init" }, randomButton { "Random" }, revertButton { "Revert" },
               copyButton { "Copy" }, pasteButton { "Paste" }, importButton { "Import...", "Miguelo Synth presets and banks, or your own Sylenth1 ones (.fxp, .fxb)" }, exportButton { "Export..." }, bankButton { "Export list...", "Save the sounds of this list as one bank file" }, deleteButton { "Delete" };
    std::unique_ptr<juce::FileChooser> chooser;
    bool updatingSelection = false;
    juce::ScopedMessageBox box;     // goes away with the window
};

} // namespace miguelo
