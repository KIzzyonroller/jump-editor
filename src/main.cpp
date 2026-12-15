#include <Geode/Geode.hpp>
#include <Geode/modify/StatsLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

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
    // Flush CCGameManager.dat so the value survives a crash or an alt-F4.
    GameManager::sharedState()->save();
    log::info("set jumps to {}, game reports {}", value, gsm->getStat(kJumpsStat));
}

class JumpEditPopup : public Popup<> {
protected:
    TextInput* m_input = nullptr;
    CCLabelBMFont* m_status = nullptr;
    CCMenuItemSpriteExtra* m_undoBtn = nullptr;

    bool setup() override {
        this->setTitle("Edit Total Jumps");

        auto layerSize = m_mainLayer->getContentSize();

        m_input = TextInput::create(220.f, "Jumps");
        m_input->setCommonFilter(CommonFilter::Uint);
        m_input->setMaxCharCount(10);
        m_input->setString(std::to_string(currentJumps()));
        m_input->setPosition({layerSize.width / 2.f, layerSize.height / 2.f + 16.f});
        m_mainLayer->addChild(m_input);

        m_status = CCLabelBMFont::create("", "goldFont.fnt");
        m_status->setScale(0.45f);
        m_status->setPosition({layerSize.width / 2.f, layerSize.height / 2.f - 14.f});
        m_mainLayer->addChild(m_status);

        auto menu = CCMenu::create();
        menu->setPosition({layerSize.width / 2.f, 36.f});
        menu->setContentSize({layerSize.width - 40.f, 40.f});
        menu->setLayout(RowLayout::create()->setGap(10.f));

        auto setBtn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Set", "goldFont.fnt", "GJ_button_01.png", 0.8f),
            this, menu_selector(JumpEditPopup::onSet)
        );
        menu->addChild(setBtn);

        m_undoBtn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Undo", "goldFont.fnt", "GJ_button_04.png", 0.8f),
            this, menu_selector(JumpEditPopup::onUndo)
        );
        m_undoBtn->setID("undo-button"_spr);
        menu->addChild(m_undoBtn);

        menu->updateLayout();
        m_mainLayer->addChild(menu);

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
        auto text = m_input->getString();
        if (text.empty()) {
            showStatus("Enter a number first");
            return;
        }

        auto parsed = numFromString<int64_t>(text);
        if (parsed.isErr()) {
            showStatus("That isn't a number");
            return;
        }

        int64_t value = parsed.unwrap();
        if (value < 0 || value > std::numeric_limits<int>::max()) {
            showStatus("Out of range (0 - 2147483647)");
            return;
        }

        int target = static_cast<int>(value);

        if (Mod::get()->getSettingValue<bool>("confirm-writes")) {
            createQuickPopup(
                "Overwrite Jumps",
                fmt::format(
                    "Set total jumps from <cy>{}</c> to <cg>{}</c>?\nThis overwrites your save.",
                    currentJumps(), target
                ),
                "Cancel", "Set",
                [this, target](auto, bool confirmed) {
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
        if (ret->initAnchored(300.f, 180.f)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(JumpEditStatsLayer, StatsLayer) {
    struct Fields {
        bool m_buttonAdded = false;
    };

    bool init() {
        if (!StatsLayer::init()) return false;
        if (m_fields->m_buttonAdded) return true;
        m_fields->m_buttonAdded = true;

        auto sprite = CCSprite::createWithSpriteFrameName("GJ_plusBtn_001.png");
        if (!sprite) {
            log::warn("couldn't load GJ_plusBtn_001.png, skipping edit button");
            return true;
        }
        sprite->setScale(0.65f);

        auto btn = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(JumpEditStatsLayer::onEditJumps)
        );
        btn->setID("edit-jumps-button"_spr);

        auto menu = CCMenu::create();
        menu->setID("jump-editor-menu"_spr);
        menu->addChild(btn);
        menu->setContentSize(btn->getScaledContentSize());
        btn->setPosition(btn->getScaledContentSize() / 2.f);

        // Anchor to the popup background when we can find it, so the button lands
        // in the right place regardless of resolution. Fall back to screen space.
        CCNode* anchor = nullptr;
        for (auto child : CCArrayExt<CCNode*>(this->getChildren())) {
            if (typeinfo_cast<CCScale9Sprite*>(child)) {
                anchor = child;
                break;
            }
        }

        float dx = Mod::get()->getSettingValue<float>("button-offset-x");
        float dy = Mod::get()->getSettingValue<float>("button-offset-y");

        if (anchor) {
            auto size = anchor->getScaledContentSize();
            auto pos = anchor->getPosition();
            menu->setPosition({pos.x + size.width / 2.f - 26.f + dx,
                               pos.y + size.height / 2.f - 26.f + dy});
        } else {
            auto win = CCDirector::sharedDirector()->getWinSize();
            menu->setPosition({win.width / 2.f + 190.f + dx, win.height / 2.f + 115.f + dy});
        }

        this->addChild(menu, 100);
        return true;
    }

    void onEditJumps(CCObject*) {
        if (auto popup = JumpEditPopup::create()) {
            popup->show();
        }
    }
};
