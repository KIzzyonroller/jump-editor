#include <Geode/Geode.hpp>
#include <Geode/modify/StatsLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

#include <cerrno>
#include <cstdlib>
#include <limits>

using namespace geode::prelude;

// Stat IDs are the same keys GD writes to CCGameManager.dat as GS_value/<id>.
// 1 is total jumps. (2 is attempts, 3 completed levels, and so on.)
static constexpr const char* kJumpsStat = "1";

// Key used to stash the value we overwrote, so the popup can offer an undo.
static constexpr const char* kUndoKey = "previous-jumps";

static int currentJumps() {
    return GameStatsManager::sharedState()->getStat(kJumpsStat);
}

static void writeJumps(int value) {
    auto gsm = GameStatsManager::sharedState();
    Mod::get()->setSavedValue<int>(kUndoKey, gsm->getStat(kJumpsStat));
    gsm->setStat(kJumpsStat, value);
    // Flush CCGameManager.dat synchronously so the value survives an alt-F4.
    GameManager::sharedState()->save(false);
    log::info("set jumps to {}, game reports {}", value, gsm->getStat(kJumpsStat));
}

class JumpEditPopup : public Popup {
protected:
    TextInput* m_input = nullptr;
    CCLabelBMFont* m_status = nullptr;
    CCMenuItemSpriteExtra* m_undoBtn = nullptr;

    bool init() {
        if (!Popup::init(300.f, 180.f)) return false;

        this->setTitle("Edit Total Jumps");

        m_input = TextInput::create(220.f, "Jumps");
        m_input->setCommonFilter(CommonFilter::Uint);
        m_input->setMaxCharCount(10);
        m_input->setString(std::to_string(currentJumps()));
        m_input->setID("jumps-input"_spr);
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, ccp(0.f, 18.f));

        m_status = CCLabelBMFont::create("", "goldFont.fnt");
        m_status->setScale(0.4f);
        m_status->setID("status-label"_spr);
        m_mainLayer->addChildAtPosition(m_status, Anchor::Center, ccp(0.f, -16.f));

        auto menu = CCMenu::create();
        menu->setContentSize({260.f, 40.f});
        menu->setLayout(RowLayout::create()->setGap(10.f));
        menu->setID("button-menu"_spr);

        auto setBtn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Set", "goldFont.fnt", "GJ_button_01.png", 0.8f),
            this, menu_selector(JumpEditPopup::onSet)
        );
        setBtn->setID("set-button"_spr);
        menu->addChild(setBtn);

        m_undoBtn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Undo", "goldFont.fnt", "GJ_button_04.png", 0.8f),
            this, menu_selector(JumpEditPopup::onUndo)
        );
        m_undoBtn->setID("undo-button"_spr);
        menu->addChild(m_undoBtn);

        menu->updateLayout();
        m_mainLayer->addChildAtPosition(menu, Anchor::Bottom, ccp(0.f, 32.f));

        // Only offer undo if we've actually overwritten something before.
        m_undoBtn->setVisible(Mod::get()->getSavedValue<int>(kUndoKey, -1) >= 0);

        return true;
    }

    void showStatus(std::string const& text) {
        m_status->setString(text.c_str());
    }

    void commit(int value) {
        writeJumps(value);
        int readBack = currentJumps();
        if (readBack == value) {
            showStatus(fmt::format("Jumps set to {}", readBack));
        } else {
            // GD keeps a pending delta alongside the stored stat; if the number on
            // the stats page disagrees, that's usually why. See README.
            showStatus(fmt::format("Wrote {}, game reports {}", value, readBack));
        }
        m_input->setString(std::to_string(readBack));
        if (m_undoBtn) m_undoBtn->setVisible(true);
    }

    void onSet(CCObject*) {
        auto const& text = m_input->getString();
        if (text.empty()) {
            showStatus("Enter a number first");
            return;
        }

        errno = 0;
        char* end = nullptr;
        long long parsed = std::strtoll(text.c_str(), &end, 10);
        if (end == text.c_str() || *end != '\0' || errno == ERANGE) {
            showStatus("That isn't a number");
            return;
        }
        if (parsed < 0 || parsed > std::numeric_limits<int>::max()) {
            showStatus("Out of range (0 - 2147483647)");
            return;
        }

        int target = static_cast<int>(parsed);

        if (Mod::get()->getSettingValue<bool>("confirm-writes")) {
            createQuickPopup(
                "Overwrite Jumps",
                fmt::format(
                    "Set total jumps from <cy>{}</c> to <cg>{}</c>?\nThis overwrites your save.",
                    currentJumps(), target
                ),
                "Cancel", "Set",
                [this, target](FLAlertLayer*, bool confirmed) {
                    if (confirmed) this->commit(target);
                }
            );
        } else {
            this->commit(target);
        }
    }

    void onUndo(CCObject*) {
        int previous = Mod::get()->getSavedValue<int>(kUndoKey, -1);
        if (previous < 0) {
            showStatus("Nothing to undo");
            return;
        }
        writeJumps(previous);
        m_input->setString(std::to_string(currentJumps()));
        showStatus(fmt::format("Restored {}", currentJumps()));
    }

public:
    static JumpEditPopup* create() {
        auto ret = new JumpEditPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// StatsLayer has no init() of its own - it inherits GJDropDownLayer's - so
// customSetup() is the hook. It runs once, after the layer builds its contents.
class $modify(JumpEditStatsLayer, StatsLayer) {
    void customSetup() {
        StatsLayer::customSetup();

        auto sprite = CCSprite::createWithSpriteFrameName("GJ_plusBtn_001.png");
        if (!sprite) {
            log::warn("couldn't load GJ_plusBtn_001.png, skipping edit button");
            return;
        }
        sprite->setScale(0.65f);

        auto btn = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(JumpEditStatsLayer::onEditJumps)
        );
        btn->setID("edit-jumps-button"_spr);

        auto menu = CCMenu::create();
        menu->setID("jump-editor-menu"_spr);
        menu->setContentSize(btn->getScaledContentSize());
        btn->setPosition(ccp(
            btn->getScaledContentSize().width / 2.f,
            btn->getScaledContentSize().height / 2.f
        ));
        menu->addChild(btn);

        float dx = Mod::get()->getSettingValue<float>("button-offset-x");
        float dy = Mod::get()->getSettingValue<float>("button-offset-y");

        // Anchor to the stats list box when it's there, so the button lands in
        // the right spot at any resolution. Fall back to screen space.
        if (m_listLayer) {
            auto pos = m_listLayer->getPosition();
            auto size = m_listLayer->getContentSize();
            menu->setPosition(ccp(
                pos.x + size.width - 8.f + dx,
                pos.y + size.height + 12.f + dy
            ));
        } else {
            auto win = CCDirector::sharedDirector()->getWinSize();
            menu->setPosition(ccp(
                win.width / 2.f + 180.f + dx,
                win.height / 2.f + 110.f + dy
            ));
        }

        m_mainLayer->addChild(menu, 100);
    }

    void onEditJumps(CCObject*) {
        if (auto popup = JumpEditPopup::create()) {
            popup->show();
        }
    }
};
