// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "PresetBrowser.h"

#include <set>

namespace miguelo
{
namespace
{
constexpr const char* kOwn = "My presets"; // the bank of the single ones

/** Runs an action later, unless the window has been closed. */
template <typename Action>
std::function<void()> later (PresetBrowser* browser, Action action)
{
    return [safe = juce::Component::SafePointer<PresetBrowser> (browser), action] { if (safe != nullptr) action (*safe); };
}
}

//==============================================================================
class PresetBrowser::CategoryList : public juce::Component
{
public:
    explicit CategoryList (PresetBrowser& b) : browser (b) {}

    void setCounts (juce::StringArray names, juce::Array<int> counts)
    {
        rows = std::move (names);
        numbers = std::move (counts);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < rows.size(); ++i)
        {
            const auto r = rowBounds (i);
            const bool selected = (i == 0 && browser.category.isEmpty()) || rows[i] == browser.category;
            if (selected)
            {
                g.setColour (colours::banana);
                g.fillRoundedRectangle (r, 8.0f);
            }
            const auto text = r.reduced (12.0f, 0.0f);
            drawLabel (g, rows[i], text, FontWeight::SemiBold, 15.0f, selected ? colours::ink : colours::cream, juce::Justification::centredLeft);
            drawLabel (g, juce::String (numbers[i]), text, FontWeight::Medium, 12.5f, selected ? colours::ink : colours::creamDim, juce::Justification::centredRight);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int row = (int) (e.position.y / kRowHeight);
        if (! juce::isPositiveAndBelow (row, rows.size())) return;
        browser.category = row == 0 ? juce::String() : rows[row];
        browser.applyFilter();
        repaint();
    }

private:
    static constexpr float kRowHeight = 27.0f;
    juce::Rectangle<float> rowBounds (int i) const { return { 0.0f, (float) i * kRowHeight, (float) getWidth(), kRowHeight - 1.0f }; }

    PresetBrowser& browser;
    juce::StringArray rows;
    juce::Array<int> numbers;
};

//==============================================================================
class PresetBrowser::SaveForm : public juce::Component
{
public:
    SaveForm (PresetBrowser& b) : browser (b)
    {
        auto setUp = [this] (juce::TextEditor& t, const juce::String& hint)
        {
            t.setFont (getFont (FontWeight::Medium, 16.0f));
            t.setTextToShowWhenEmpty (hint, colours::inkLine);
            t.setTitle (hint);
            t.setIndents (9, 7);
            t.onEscapeKey = [this] { setVisible (false); };
            t.onReturnKey = [this] { save (false); };
            addAndMakeVisible (t);
        };
        setUp (name, "Name");
        setUp (author, "Author");
        setUp (comment, "Comment");
        for (const auto& c : PresetLibrary::getCategories()) category.addItem (c, category.getNumItems() + 1);
        category.setTitle ("Category");
        where.setTitle ("Bank");
        where.setTooltip ("Choose a bank, or type the name of a new one");
        where.setEditableText (true);
        where.onChange = [this] { forgetQuestion(); };
        for (auto* box : { &category, &where }) addAndMakeVisible (box);
        for (auto* button : { &ok, &cancel, &replace }) addAndMakeVisible (button);
        ok.onClick = [this] { save (false); };
        replace.onClick = [this] { save (true); };
        cancel.onClick = [this] { setVisible (false); };
        replace.setVisible (false);
        name.setInputRestrictions (64);
        author.setInputRestrictions (64);
        comment.setInputRestrictions (500);
        name.onTextChange = [this] { forgetQuestion(); };
    }

    void open()
    {
        const auto& presets = browser.context.processor.getPresets();
        const auto current = presets.getCurrent();
        // It goes back to where it came from, or into the bank that is open
        where.clear (juce::dontSendNotification);
        places.clear();
        for (const auto& b : browser.banks)
            if (b.kind == Bank::Own || b.kind == Bank::Named)
            {
                where.addItem (b.name, where.getNumItems() + 1);
                places.add (b.kind == Bank::Own ? juce::String() : b.name);
            }
        const auto target = browser.canChange (presets.getCurrentIndex()) ? current.bank : browser.bank.kind == Bank::Named ? browser.bank.name : juce::String();
        where.setSelectedItemIndex (juce::jmax (0, places.indexOf (target)), juce::dontSendNotification);
        name.setText (current.name, false);
        author.setText (current.author, false);
        comment.setText (current.comment, false);
        const int index = PresetLibrary::getCategories().indexOf (current.category);
        category.setSelectedItemIndex (index >= 0 ? index : PresetLibrary::getCategories().size() - 1);
        replace.setVisible (false);
        message.clear();
        note = presets.doLocksChangeSound() ? "Locked controls are saved as they sound now" : juce::String();
        setVisible (true);
        toFront (true);
        name.grabKeyboardFocus();
        name.selectAll();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.45f));
        drawPanel (g, box().toFloat());
        drawTitlePill (g, "SAVE PRESET", box().getTopLeft().toFloat() + juce::Point<float> (16.0f, 14.0f), colours::banana, 22.0f);
        drawLabel (g, message.isEmpty() ? note : message, box().removeFromBottom (78).removeFromTop (22).toFloat(), FontWeight::Medium, 14.0f, message.isEmpty() ? colours::creamDim : colours::partB);
    }

    void resized() override
    {
        auto r = box().reduced (18, 14).withTrimmedTop (34);
        name.setBounds (r.removeFromTop (32));
        r.removeFromTop (8);
        auto row = r.removeFromTop (30);
        category.setBounds (row.removeFromRight (120));
        where.setBounds (row.withTrimmedRight (8));
        r.removeFromTop (8);
        author.setBounds (r.removeFromTop (32));
        r.removeFromTop (8);
        comment.setBounds (r.removeFromTop (32));
        auto buttons = r.removeFromBottom (30);
        for (auto* button : { &ok, &cancel, &replace })
        {
            button->setBounds (buttons.removeFromRight (90));
            buttons.removeFromRight (8);
        }
    }

private:
    juce::Rectangle<int> box() const { return getLocalBounds().withSizeKeepingCentre (400, 290); }

    /** Whether to replace something: the question was about another name or bank. */
    void forgetQuestion()
    {
        replace.setVisible (false);
        message.clear();
        repaint();
    }

    void save (bool overwrite)
    {
        const auto typed = where.getText().trim();
        const int place = where.getSelectedItemIndex(); // -1 = typed. A folder can have the name of the single ones
        const auto target = place >= 0 ? places[place] : typed == kOwn ? juce::String() : typed;
        const auto result = browser.context.processor.getPresets().saveUserPreset (name.getText().trim(), category.getText(), author.getText().trim(), comment.getText().trim(),
                                                                                   target, overwrite);
        if (result.wasOk())
        {
            setVisible (false);
            browser.leaveFavourites();
            browser.report (result, name.getText().trim() + " saved");
            return;
        }
        message = result.getErrorMessage();
        replace.setVisible (! overwrite && name.getText().trim().isNotEmpty());
        repaint();
    }

    PresetBrowser& browser;
    juce::TextEditor name, author, comment;
    juce::ComboBox category, where;
    juce::StringArray places;       // the banks in `where`, empty = the single ones
    TinyButton ok { "Save" }, cancel { "Cancel" }, replace { "Replace" };
    juce::String message, note;
};

//==============================================================================
/** At the left end of a row. The rest of the row belongs to the list. */
class PresetBrowser::Star : public juce::Component
{
public:
    explicit Star (PresetBrowser& b) : browser (b), button (b.list)
    {
        setInterceptsMouseClicks (false, true);
        addAndMakeVisible (button);
        button.onClick = [this]
        {
            if (browser.list.getViewport()->isCurrentlyScrollingOnDrag()) return; // the star has only followed the finger
            browser.setFavourite (browser.context.processor.getPresets().find (preset), ! preset.isFavourite);
        };
        button.onRightClick = [this] { browser.showRowMenu (browser.context.processor.getPresets().find (preset)); };
    }

    void show (const PresetInfo& p, bool isSelected)
    {
        // The list may change between press and release: a click elsewhere accepts the name that is being typed. It still means the preset that was here.
        // Only the mouse knows: a button does not look pressed while the mouse is off it, but does for a moment after a screen reader has pressed it
        if (! button.isMouseButtonDown()) preset = p;
        button.isOnBanana = isSelected;
        button.setToggleState (p.isFavourite, juce::dontSendNotification);
        button.setTitle ("Favourite: " + p.name);
        button.setTooltip (p.isFavourite ? "Remove from favourites" : "Add to favourites");
        button.repaint();
    }

    void resized() override { button.setBounds (getLocalBounds().removeFromLeft (kStarWidth)); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return createIgnoredAccessibilityHandler (*this); }

    PresetInfo preset; // what a click means

private:
    struct Button : TinyButton
    {
        explicit Button (juce::ListBox& l) : TinyButton ("Favourite"), list (l) { setToggleable (true); } // else screen readers do not say whether it is one

        void mouseUp (const juce::MouseEvent& e) override
        {
            const SafePointer<Button> self (this);
            TinyButton::mouseUp (e); // the click, which may take the row away
            if (self != nullptr) list.updateContent(); // from now on it means the preset that is here
        }

        void paintButton (juce::Graphics& g, bool isOver, bool isDown) override
        {
            juce::Path star;
            star.addStar (getLocalBounds().toFloat().getCentre().translated (1.5f, 0.5f), 5, 3.4f, 7.5f);
            const auto colour = isOnBanana ? colours::ink : colours::banana;
            g.setColour (isDown ? colour.withAlpha (0.6f) : colour);
            if (getToggleState()) g.fillPath (star);
            else if (! isOver)    g.setColour (isOnBanana ? colours::ink.withAlpha (0.45f) : colours::inkLine); // fingers do not hover, so it is always there
            g.strokePath (star, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved));
        }

        juce::ListBox& list;
        bool isOnBanana = false;
    };

    PresetBrowser& browser;
    Button button;
};

//==============================================================================
bool PresetBrowser::Bank::contains (const PresetInfo& p) const
{
    switch (kind)
    {
        case Favourites: return p.isFavourite;
        case Factory: return p.isFactory;
        case Own:     return ! p.isFactory && p.bank.isEmpty();
        case Named:   return ! p.isFactory && p.bank == name;
        case All:     break;
    }
    return true;
}

PresetBrowser::PresetBrowser (GuiContext& c, std::function<void()> onClose)
    : context (c), close (std::move (onClose)), categories (std::make_unique<CategoryList> (*this)), form (std::make_unique<SaveForm> (*this))
{
    auto& presets = c.processor.getPresets();
    search.setFont (getFont (FontWeight::Medium, 16.0f));
    search.setTextToShowWhenEmpty ("Search...", colours::inkLine);
    search.setTitle ("Search");
    search.setIndents (10, 5);
    search.onTextChange = [this] { applyFilter(); };
    search.onEscapeKey = [this] { close(); };
    list.setRowHeight (27);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    renamer.setFont (getFont (FontWeight::SemiBold, 15.5f));
    renamer.setIndents (6, 3);
    renamer.setInputRestrictions (64);
    renamer.setTitle ("Name");
    renamer.onReturnKey = [this] { finishRenaming (true); list.grabKeyboardFocus(); };
    renamer.onEscapeKey = [this] { finishRenaming (false); list.grabKeyboardFocus(); };
    renamer.onFocusLost = [this] { finishRenaming (true); };

    bankSelector.onChange = [this]
    {
        if (const int i = bankSelector.getSelectedItemIndex(); juce::isPositiveAndBelow (i, (int) banks.size())) selectBank (banks[(size_t) i]);
    };
    bankSelector.onMenuClosed = [this] (juce::Component* clicked)
    {
        if (! isShowing()) return;
        // The arrow keys are for its sounds now, unless the menu went away because of a click in a field
        if (clicked != nullptr && clicked != &bankSelector && isParentOf (clicked)) clicked->grabKeyboardFocus();
        else                                                                        list.grabKeyboardFocus();
    };
    bankSelector.setTitle ("Bank");

    addAndMakeVisible (*categories);
    addAndMakeVisible (bankSelector);
    addAndMakeVisible (search);
    addAndMakeVisible (list);
    for (auto* b : { &closeButton, &saveButton, &initButton, &randomButton, &revertButton, &copyButton, &pasteButton, &importButton, &exportButton, &bankButton, &deleteButton })
        addAndMakeVisible (b);
    addChildComponent (renamer);
    addChildComponent (*form);

    closeButton.onClick = [this] { close(); };
    saveButton.onClick = [this] { askToSave(); };
    initButton.onClick = [&presets] { presets.initPatch(); };
    randomButton.onClick = [&presets] { presets.randomise (false); };
    revertButton.onClick = [&presets] { presets.revert(); };
    copyButton.onClick = [this] { copyCurrent(); };
    pasteButton.onClick = [this] { pasteAsCurrent(); };
    importButton.onClick = [this] { showImportMenu(); };
    exportButton.onClick = [this] { exportCurrent(); };
    bankButton.onClick = [this] { exportList(); };
    deleteButton.onClick = [this] { showDeleteMenu(); };

    presets.addChangeListener (this);
    setWantsKeyboardFocus (true);
}

void PresetBrowser::BankSelector::showPopup()
{
    ComboBox::showPopup();
    juce::ModalComponentManager::getInstance()->attachCallback (getCurrentlyModalComponent(), juce::ModalCallbackFunction::create ([safe = SafePointer<BankSelector> (this)] (int)
    {
        // Next the box itself takes the keyboard, whoever has it
        juce::MessageManager::callAsync ([safe, focused = SafePointer<Component> (getCurrentlyFocusedComponent())] { if (safe != nullptr) safe->onMenuClosed (focused); });
    }));
}

PresetBrowser::~PresetBrowser()
{
    context.processor.getPresets().removeChangeListener (this);
}

void PresetBrowser::report (const juce::Result& r, const juce::String& success)
{
    if (context.onMessage) context.onMessage (r.wasOk() ? success : r.getErrorMessage());
}

void PresetBrowser::refresh()
{
    if (! isVisible()) return; // reading the list can wait until somebody wants to see it

    const auto& presets = context.processor.getPresets();
    std::vector<Bank> found { { Bank::All, "All banks" }, { Bank::Favourites, "Favourites" }, { Bank::Factory, "Factory" }, { Bank::Own, kOwn } };
    for (int i = 0; i < presets.getNumPresets(); ++i)
        if (const auto& p = presets.getPreset (i); p.bank.isNotEmpty() && ! (found.back() == Bank { Bank::Named, p.bank })) found.push_back ({ Bank::Named, p.bank });
    if (std::exchange (banks, found) != found)
    {
        bankSelector.clear (juce::dontSendNotification);
        for (const auto& b : banks)
        {
            // Nothing stops the user from giving a bank one of the names above it
            const bool isTaken = b.kind == Bank::Named && std::any_of (banks.begin(), banks.end(), [&b] (const Bank& other) { return other.kind != Bank::Named && other.name.equalsIgnoreCase (b.name); });
            bankSelector.addItem (isTaken ? b.name + " (bank)" : b.name, bankSelector.getNumItems() + 1);
        }
    }
    selectBank (bank);
}

void PresetBrowser::selectBank (const Bank& wanted)
{
    const auto it = std::find (banks.begin(), banks.end(), wanted);
    const auto index = it == banks.end() ? 0 : std::distance (banks.begin(), it); // it may be gone
    bank = banks[(size_t) index];
    bankSelector.setSelectedItemIndex ((int) index, juce::dontSendNotification);

    const auto& presets = context.processor.getPresets();
    juce::StringArray names { "All" };
    juce::Array<int> counts { 0 };
    for (const auto& c : PresetLibrary::getCategories()) { names.add (c); counts.add (0); }
    for (int i = 0; i < presets.getNumPresets(); ++i)
        if (const auto& p = presets.getPreset (i); bank.contains (p))
        {
            ++counts.getReference (0);
            if (const int row = names.indexOf (p.category, true, 1); row > 0) ++counts.getReference (row);
        }
    categories->setCounts (names, counts);
    applyFilter();
}

void PresetBrowser::applyFilter()
{
    const auto& presets = context.processor.getPresets();
    const auto text = search.getText().trim();
    const Filter filter { bank, category, text };
    const bool changed = std::exchange (shown, filter) != filter;
    if (changed) leaving.clear();
    std::set<int> staying;
    for (const auto& p : leaving) staying.insert (presets.find (p));
    visible.clear();
    for (int i = 0; i < presets.getNumPresets(); ++i)
    {
        const auto& p = presets.getPreset (i);
        const bool matches = text.isEmpty() || p.name.containsIgnoreCase (text) || p.category.containsIgnoreCase (text) || p.author.containsIgnoreCase (text) || p.comment.containsIgnoreCase (text);
        if (matches && (bank.contains (p) || staying.contains (i)) && (category.isEmpty() || p.category.equalsIgnoreCase (category))) visible.push_back (i);
    }
    list.updateContent();

    const int current = presets.getCurrentIndex(), row = getCurrentRow();
    const juce::ScopedValueSetter<bool> guard (updatingSelection, true);
    // Who gives stars far away from the current preset, or deletes something there, wants to stay there. Everybody else sees it, with those that follow
    const std::pair latest (presets.getLoadCount(), presets.getCurrent().name);
    const bool isAnother = std::exchange (lastCurrent, latest) != latest && row >= 0, staysThere = ! changed && ! isAnother;
    if (row >= 0) list.selectRow (row, staysThere);
    else          list.deselectAllRows();
    if (! staysThere) list.scrollToEnsureRowIsOnscreen (std::max (row, 0)); // a new list would begin somewhere in the middle

    revertButton.setEnabled (presets.isModified());
    deleteButton.setEnabled (canChange (current) || bank.kind == Bank::Named || (bank.kind == Bank::Favourites && isFavourite (current)));
    placeRenamer();
    list.repaint();
    repaint();
}

int PresetBrowser::getCurrentRow() const
{
    const auto it = std::find (visible.begin(), visible.end(), context.processor.getPresets().getCurrentIndex());
    return it != visible.end() ? (int) std::distance (visible.begin(), it) : -1;
}

void PresetBrowser::step (int direction)
{
    if (visible.empty()) return;
    const int count = (int) visible.size(), row = getCurrentRow();
    context.processor.getPresets().load (visible[(size_t) (direction > 0 ? (row + 1) % count : row <= 0 ? count - 1 : row - 1)]); // as loadNext() and loadPrevious()
}

void PresetBrowser::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    const auto& presets = context.processor.getPresets();
    if (! juce::isPositiveAndBelow (row, (int) visible.size()) || visible[(size_t) row] >= presets.getNumPresets()) return;
    const auto& p = presets.getPreset (visible[(size_t) row]);

    auto r = juce::Rectangle<int> (width, height).toFloat().reduced (3.0f, 1.0f);
    if (selected)
    {
        g.setColour (colours::banana);
        g.fillRoundedRectangle (r, 6.0f);
    }
    r = r.reduced (10.0f, 0.0f).withLeft ((float) kStarWidth);
    const auto dim = selected ? colours::ink.withAlpha (0.75f) : colours::creamDim;
    const auto origin = p.isFactory ? juce::String ("Factory") : p.author.isNotEmpty() ? p.author : p.bank.isNotEmpty() ? p.bank : juce::String ("User");
    drawLabel (g, origin, r.removeFromRight (120.0f), FontWeight::Medium, 12.5f, dim, juce::Justification::centredRight);
    r.removeFromRight (10.0f);
    drawLabel (g, p.category, r.removeFromRight (56.0f), FontWeight::Medium, 12.5f, dim, juce::Justification::centredLeft);
    drawLabel (g, juce::String (p.number), r.removeFromLeft ((float) kNumberWidth).withTrimmedRight (8.0f), FontWeight::Medium, 12.5f, dim, juce::Justification::centredRight);
    drawLabel (g, p.name, r, FontWeight::SemiBold, 15.5f, selected ? colours::ink : colours::cream, juce::Justification::centredLeft);
}

juce::String PresetBrowser::getNameForRow (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) visible.size())) return {};
    const auto& p = context.processor.getPresets().getPreset (visible[(size_t) row]);
    return p.isFavourite ? p.name + ", favourite" : p.name;
}

juce::Component* PresetBrowser::refreshComponentForRow (int row, bool selected, juce::Component* existing)
{
    std::unique_ptr<Star> star (static_cast<Star*> (existing)); // ours to delete, or to give back
    const auto& presets = context.processor.getPresets();
    if (! juce::isPositiveAndBelow (row, (int) visible.size()) || visible[(size_t) row] >= presets.getNumPresets()) return nullptr;
    if (star == nullptr) star = std::make_unique<Star> (*this);
    star->show (presets.getPreset (visible[(size_t) row]), selected);
    return star.release();
}

void PresetBrowser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) visible.size())) return;
    auto& presets = context.processor.getPresets();
    const int index = visible[(size_t) row];
    if (e.mods.isPopupMenu()) showRowMenu (index);
    else if (e.getNumberOfClicks() < 2 || index != presets.getCurrentIndex()) presets.load (index); // one click loads the current one again, too
}

void PresetBrowser::listBoxItemDoubleClicked (int, const juce::MouseEvent& e) { if (! e.mods.isPopupMenu()) close(); }

void PresetBrowser::selectedRowsChanged (int row)
{
    // What the mouse selects goes through listBoxItemClicked()
    if (updatingSelection || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return;
    if (juce::isPositiveAndBelow (row, (int) visible.size()) && visible[(size_t) row] != context.processor.getPresets().getCurrentIndex())
        context.processor.getPresets().load (visible[(size_t) row]);
}

bool PresetBrowser::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey) { close(); return true; }
    const int current = context.processor.getPresets().getCurrentIndex();
    if (key == juce::KeyPress::F2Key) { startRenaming (current); return true; }
    if (key == juce::KeyPress::F3Key) { toggleFavourite(); return true; }
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey) return list.keyPressed (key);
    return false;
}

void PresetBrowser::deleteKeyPressed (int)
{
    const int current = context.processor.getPresets().getCurrentIndex();
    if (bank.kind == Bank::Favourites) setFavourite (current, false); // it leaves this list, not the disk
    else                               confirmDeletion (current);
}

void PresetBrowser::visibilityChanged()
{
    if (! isVisible())
    {
        finishRenaming (true);
        form->setVisible (false);
        return;
    }
    leaving.clear();
    context.processor.getPresets().rescanFavourites(); // another program may have the same window open
    refresh();
    if (isShowing()) list.grabKeyboardFocus();
}

//==============================================================================
void PresetBrowser::askToSave() { form->open(); }

void PresetBrowser::copyCurrent()
{
    context.processor.getPresets().copyToClipboard();
    report (juce::Result::ok(), "Preset copied");
}

void PresetBrowser::pasteAsCurrent()
{
    if (! context.processor.getPresets().pasteFromClipboard()) report (juce::Result::fail ("No preset in the clipboard"), {});
}

//==============================================================================
bool PresetBrowser::isFavourite (int index) const { return index >= 0 && context.processor.getPresets().getPreset (index).isFavourite; }

bool PresetBrowser::setFavourite (int index, bool shouldBe)
{
    if (index < 0) return false;
    auto& presets = context.processor.getPresets();
    // The row stays: the next one would slip under the mouse, and one can give the star back
    if (bank.kind == Bank::Favourites && isFavourite (index)) leaving.push_back (presets.getPreset (index));
    const auto result = presets.setFavourite (index, shouldBe);
    if (result.failed()) report (result, {});
    list.updateContent(); // a screen reader switches the button before it asks
    return result.wasOk();
}

/** The one that sounds. Its star may be out of sight, so words say what has become of it. */
void PresetBrowser::toggleFavourite()
{
    const auto& presets = context.processor.getPresets();
    const int current = presets.getCurrentIndex();
    if (current < 0) { report (juce::Result::ok(), "Only a saved preset can be a favourite"); return; }
    const auto name = presets.getPreset (current).name;
    const bool shouldBe = ! isFavourite (current);
    if (setFavourite (current, shouldBe)) report (juce::Result::ok(), name + (shouldBe ? " is a favourite now" : " is no longer a favourite"));
}

/** For a preset that has just come: the favourites do not show it, unless it has taken the place of one. */
void PresetBrowser::leaveFavourites()
{
    if (bank.kind == Bank::Favourites && ! isFavourite (context.processor.getPresets().getCurrentIndex())) bank = banks.front();
}

//==============================================================================
/** What one can do with a preset without loading it first. */
void PresetBrowser::showRowMenu (int index)
{
    if (index < 0) return;
    const auto preset = context.processor.getPresets().getPreset (index);

    // The list may change while the menu is open
    auto add = [this, preset] (juce::PopupMenu& menu, const juce::String& text, void (*action) (PresetBrowser&, PresetManager&, int))
    {
        menu.addItem (text, later (this, [preset, action] (PresetBrowser& b)
        {
            auto& presets = b.context.processor.getPresets();
            if (const int now = presets.find (preset); now >= 0) action (b, presets, now);
        }));
    };
    juce::PopupMenu menu;
    menu.addSectionHeader (preset.name);
    add (menu, "Load", [] (PresetBrowser&, PresetManager& p, int i) { p.load (i); });
    add (menu, "Copy", [] (PresetBrowser& b, PresetManager& p, int i) { p.copyToClipboard (i); b.report (juce::Result::ok(), p.getPreset (i).name + " copied"); });
    if (preset.isFavourite) add (menu, "Remove from favourites", [] (PresetBrowser& b, PresetManager&, int i) { b.setFavourite (i, false); });
    else                    add (menu, "Add to favourites", [] (PresetBrowser& b, PresetManager&, int i) { b.setFavourite (i, true); });
    if (canChange (index))
    {
        const bool isInBankFile = preset.isInBankFile;
        add (menu, isInBankFile ? "Paste before this one" : "Paste as a new preset", [] (PresetBrowser& b, PresetManager&, int i) { b.pasteAt (i, false); });
        if (isInBankFile) add (menu, "Paste over this one...", [] (PresetBrowser& b, PresetManager&, int i) { b.pasteAt (i, true); });
        menu.addSeparator();
        add (menu, "Rename", [] (PresetBrowser& b, PresetManager&, int i) { b.startRenaming (i); });
        add (menu, "Delete...", [] (PresetBrowser& b, PresetManager&, int i) { b.confirmDeletion (i); });
    }
    menu.setLookAndFeel (&getLookAndFeel());
    // Without the list as its target it would close by itself in hosts that run the plug-in in another process
    const juce::Rectangle<int> mouse { juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition() };
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (list).withTargetScreenArea (mouse).withParentComponent (context.menuParent),
                        [again = later (this, [] (PresetBrowser& b) { b.applyFilter(); })] (int) { again(); }); // the current preset is the selected one
}

//==============================================================================
void PresetBrowser::startRenaming (int index)
{
    const auto row = std::find (visible.begin(), visible.end(), index);
    if (row == visible.end()) return;
    if (! canChange (index)) { report (juce::Result::fail ("Factory presets keep their names"), {}); return; }

    list.scrollToEnsureRowIsOnscreen ((int) std::distance (visible.begin(), row));
    renamed = context.processor.getPresets().getPreset (index);
    renamer.setText (renamed->name, false);
    placeRenamer();
    renamer.setVisible (true);
    renamer.grabKeyboardFocus();
    renamer.selectAll();
}

void PresetBrowser::placeRenamer()
{
    if (! renamed.has_value()) return;
    const auto row = std::find (visible.begin(), visible.end(), context.processor.getPresets().find (*renamed));
    if (row == visible.end()) { finishRenaming (true); return; }
    const auto area = list.getRowPosition ((int) std::distance (visible.begin(), row), true) + list.getPosition();
    renamer.setBounds (area.withTrimmedLeft (kStarWidth + kNumberWidth - 7).withTrimmedRight (200));
}

void PresetBrowser::finishRenaming (bool accept)
{
    if (! renamed.has_value()) return;
    const auto preset = *std::exchange (renamed, std::nullopt); // the field comes here once more when it loses the focus
    const auto name = renamer.getText().trim();
    renamer.setVisible (false);
    auto& presets = context.processor.getPresets();
    if (! accept || name.isEmpty() || name == preset.name) return;
    const auto result = presets.renamePreset (presets.find (preset), name);
    report (result, "Now it is called " + name);
    if (result.failed()) return;

    // The typing may have ended with a click on its own star. That one, and a row that stays without its star, know it by the old name
    const auto follow = [&] (PresetInfo& p) { if (p.name == preset.name && p.file == preset.file && p.slot == preset.slot) p.name = name; };
    for (auto& p : leaving) follow (p);
    for (int row = 0; row < getNumRows(); ++row)
        if (auto* star = static_cast<Star*> (list.getComponentForRowNumber (row))) follow (star->preset);
}

//==============================================================================
void PresetBrowser::showImportMenu()
{
    juce::PopupMenu menu;
    menu.addItem ("Presets or banks...", later (this, [] (PresetBrowser& b) { b.chooseWhatToImport (false); }));
    menu.addItem ("A whole folder...", later (this, [] (PresetBrowser& b) { b.chooseWhatToImport (true); }));
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (importButton).withParentComponent (context.menuParent));
}

void PresetBrowser::chooseWhatToImport (bool wholeFolder)
{
    using Flags = juce::FileBrowserComponent;
    chooser = std::make_unique<juce::FileChooser> (wholeFolder ? "Import all presets in a folder" : "Import presets", juce::File(), wholeFolder ? "" : PresetLibrary::kImportWildcard);
    chooser->launchAsync (Flags::openMode | (wholeFolder ? Flags::canSelectDirectories : Flags::canSelectFiles | Flags::canSelectMultipleItems),
                          [safe = juce::Component::SafePointer<PresetBrowser> (this)] (const juce::FileChooser& fc)
    {
        juce::StringArray paths;
        for (const auto& f : fc.getResults()) paths.add (f.getFullPathName());
        if (safe != nullptr && ! paths.isEmpty()) safe->importFiles (paths);
    });
}

void PresetBrowser::importFiles (const juce::StringArray& paths)
{
    int sounds = 0, skipped = 0;
    juce::String failure;
    juce::File lastBank;
    for (int i = 0; i < paths.size(); ++i)
    {
        PresetLibrary::Imported imported;
        const auto result = context.processor.getPresets().importFile (juce::File (paths[i]), imported, i + 1 < paths.size()); // the last one reads the list again
        sounds += imported.count;
        skipped += imported.skipped;
        if (result.failed()) failure = result.getErrorMessage();
        else if (imported.file.hasFileExtension ("miguelobank")) lastBank = imported.file;
    }
    const auto& presets = context.processor.getPresets();
    for (int i = presets.getNumPresets(); --i >= 0 && lastBank != juce::File();)
        if (presets.getPreset (i).file == lastBank) // show what has just arrived
        {
            category.clear();
            search.clear();
            bank = { Bank::Named, presets.getPreset (i).bank };
            break;
        }
    if (sounds > 0) leaveFavourites();
    refresh();
    if (context.onMessage == nullptr) return;
    if (failure.isNotEmpty()) { context.onMessage (failure); return; }
    auto message = sounds == 1 ? juce::String ("Yummy! One new sound") : "Yummy! " + juce::String (sounds) + " new sounds";
    if (skipped > 0) message << ". " << (skipped == 1 ? juce::String ("One file") : juce::String (skipped) + " files") << " could not be read";
    context.onMessage (message);
}

/** Some systems return the name as it was typed, and have only asked about overwriting that one. */
static juce::File withExtension (const juce::File& chosen, const juce::String& extension)
{
    if (chosen.hasFileExtension (extension)) return chosen;
    return chosen.getSiblingFile (chosen.getFileName() + "." + extension).getNonexistentSibling();
}

void PresetBrowser::exportCurrent()
{
    const auto name = PresetLibrary::fileNameFor (context.processor.getPresets().getCurrent().name);
    chooser = std::make_unique<juce::FileChooser> ("Export preset", PresetLibrary::getUserFolder().getChildFile (name + ".miguelo"), "*.miguelo");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<PresetBrowser> (this)] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File()) return;
        auto& presets = safe->context.processor.getPresets();
        const auto result = presets.exportPreset (withExtension (fc.getResult(), "miguelo"));
        presets.rescanUserFolder(); // this is where the dialog starts
        safe->report (result, "Preset exported");
    });
}

void PresetBrowser::exportList()
{
    PresetList sounds;
    for (const int i : visible) sounds.push_back (context.processor.getPresets().getPreset (i));
    if (sounds.empty()) { report (juce::Result::fail ("There is nothing in this list to export"), {}); return; }

    const auto name = bank.kind == Bank::Named ? bank.name : juce::String ("My bananas");
    chooser = std::make_unique<juce::FileChooser> ("Export these " + juce::String ((int) sounds.size()) + " sounds as a bank",
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (PresetLibrary::fileNameFor (name) + ".miguelobank"), "*.miguelobank");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<PresetBrowser> (this), sounds] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File()) return;
        const auto result = PresetLibrary::writeBank (withExtension (fc.getResult(), "miguelobank"), sounds);
        safe->context.processor.getPresets().rescanUserFolder();
        safe->report (result, "Bank exported");
    });
}

void PresetBrowser::showDeleteMenu()
{
    const int current = context.processor.getPresets().getCurrentIndex();
    if (bank.kind != Bank::Named && bank.kind != Bank::Favourites) { confirmDeletion (current); return; }

    juce::PopupMenu menu;
    if (bank.kind == Bank::Favourites)
        menu.addItem ("Remove from favourites", isFavourite (current), false, later (this, [] (PresetBrowser& b) { b.setFavourite (b.context.processor.getPresets().getCurrentIndex(), false); }));
    menu.addItem ("Delete this preset...", canChange (current), false, later (this, [] (PresetBrowser& b) { b.confirmDeletion (b.context.processor.getPresets().getCurrentIndex()); }));
    if (bank.kind == Bank::Named)
        menu.addItem ("Delete the whole bank \"" + bank.name + "\"...", later (this, [name = bank.name] (PresetBrowser& b) { b.confirmBankDeletion (name); }));
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (deleteButton).withParentComponent (context.menuParent));
}

void PresetBrowser::ask (const juce::String& title, const juce::String& question, const juce::String& yes, std::function<void (PresetManager&)> action)
{
    const auto options = juce::MessageBoxOptions().withTitle (title).withMessage (question).withButton (yes, 1).withButton (juce::MessageBoxButtonOptions ("Cancel", 0).withRole (juce::MessageBoxButtonRole::cancel)).withAssociatedComponent (this);
    box = juce::AlertWindow::showScopedAsync (options, [this, action] (int result) { if (result == 1) action (context.processor.getPresets()); });
}

void PresetBrowser::confirmDeletion (int index)
{
    if (! canChange (index)) return;
    const auto preset = context.processor.getPresets().getPreset (index);
    ask ("Delete preset", "Delete \"" + preset.name + "\"? This cannot be undone.", "Delete",
         [this, preset] (PresetManager& p) { report (p.deletePreset (p.find (preset)), "Preset deleted"); });
}

void PresetBrowser::confirmBankDeletion (const juce::String& name)
{
    ask ("Delete bank", "Delete the bank \"" + name + "\" with all of its sounds?", "Delete", [this, name] (PresetManager& p) { report (p.deleteBank (name), "Bank deleted"); });
}

void PresetBrowser::pasteAt (int index, bool replace)
{
    auto& presets = context.processor.getPresets();
    const auto copied = PresetManager::readClipboard();
    if (! copied.has_value())
        report (juce::Result::fail ("No preset in the clipboard"), {});
    else if (! replace)
        report (presets.paste (*copied, index, false), copied->name + " pasted");
    else
        ask ("Replace preset", "Put \"" + copied->name + "\" in the place of \"" + presets.getPreset (index).name + "\"? This cannot be undone.", "Replace",
             [this, sound = *copied, preset = presets.getPreset (index)] (PresetManager& p) { report (p.paste (sound, p.find (preset), true), sound.name + " pasted"); });
}

bool PresetBrowser::canChange (int index) const
{
    return index >= 0 && ! context.processor.getPresets().getPreset (index).isFactory;
}

//==============================================================================
void PresetBrowser::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat().withTrimmedBottom (3.0f));
    drawTitlePill (g, "PRESETS", { 16.0f, 13.0f }, colours::banana, 24.0f);
    drawWell (g, list.getBounds().toFloat().expanded (3.0f), 9.0f);

    const auto& presets = context.processor.getPresets();
    bool hasNone = bank.kind == Bank::Favourites && visible.empty(); // not even one that the search or the category hides
    for (int i = 0; hasNone && i < presets.getNumPresets(); ++i) hasNone = ! presets.getPreset (i).isFavourite;
    if (hasNone) drawLabel (g, "Click the star of a sound to find it here", list.getBounds().toFloat(), FontWeight::Medium, 15.5f, colours::creamDim);

    const auto p = presets.getCurrent();
    const auto info = p.name + (p.author.isNotEmpty() ? "  by " + p.author : juce::String()) + (p.comment.isNotEmpty() ? "  -  " + p.comment : juce::String());
    drawLabel (g, info, { 18.0f, (float) getHeight() - 74.0f, (float) getWidth() - 36.0f, 20.0f }, FontWeight::Medium, 14.0f, colours::creamDim, juce::Justification::centredLeft);
}

void PresetBrowser::resized()
{
    form->setBounds (getLocalBounds());
    auto r = getLocalBounds().reduced (16, 12);
    auto top = r.removeFromTop (28);
    closeButton.setBounds (top.removeFromRight (60));
    top.removeFromRight (10);
    search.setBounds (top.removeFromRight (200));
    top.removeFromRight (8);
    bankSelector.setBounds (top.removeFromRight (230));
    r.removeFromTop (12);

    auto bottom = r.removeFromBottom (30).withTrimmedBottom (3);
    r.removeFromBottom (28);
    const int gap = 6;
    TinyButton* const buttons[] { &saveButton, &initButton, &randomButton, &revertButton, &copyButton, &pasteButton, &importButton, &exportButton, &bankButton, &deleteButton };
    const int widths[] { 86, 48, 68, 60, 50, 54, 72, 72, 104, 60 };
    for (int i = 0; i < 10; ++i)
    {
        buttons[i]->setBounds (bottom.removeFromLeft (widths[i]));
        bottom.removeFromLeft (gap);
    }

    categories->setBounds (r.removeFromLeft (150).withTrimmedTop (-2));
    r.removeFromLeft (14);
    list.setBounds (r.reduced (3));
}

} // namespace miguelo
