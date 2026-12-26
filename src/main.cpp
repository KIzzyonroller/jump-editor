#include <Geode/Geode.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <limits>

using namespace geode::prelude;

// Per-level play stats live on GJGameLevel as seed-obfuscated ints. The Geode
// SeedValue wrapper handles the encoding, so these read and assign like ints.
static int levelJumps(GJGameLevel* level) {
    return level->m_jumps.value();
}

static int levelId(GJGameLevel* level) {
    return level->m_levelID.value();
}

// Unuploaded created levels all report ID 0, so fall back to the name to keep
// their records from overwriting each other.
static std::string levelKey(GJGameLevel* level) {
    int id = levelId(level);
    if (id == 0) {
        return fmt::format("local-{}", level->m_levelName.c_str());
    }
    return fmt::format("{}", id);
}

static std::string undoKeyFor(GJGameLevel* level) {
    return fmt::format("previous-jumps-{}", levelKey(level));
}

// The jump count this mod believes is correct for the level. PlayLayer writes
// its own figure from a baseline that predates our edit, so we keep a shadow
// record and re-assert it after every commit.
static std::string targetKeyFor(GJGameLevel* level) {
    return fmt::format("target-jumps-{}", levelKey(level));
}

static void writeJumps(GJGameLevel* level, int value) {
    Mod::get()->setSavedValue<int>(undoKeyFor(level), levelJumps(level));
    Mod::get()->setSavedValue<int>(targetKeyFor(level), value);
    level->m_jumps = value;
    // Persist the level record, then flush the save file.
    GameLevelManager::sharedState()->saveLevel(level);
    GameManager::sharedState()->save(false);
    log::info("level {}: set jumps to {}, game reports {}", levelId(level), value, levelJumps(level));
}

class JumpEditPopup : public Popup {
protected:
    GJGameLevel* m_level = nullptr;
    TextInput* m_input = nullptr;
    CCLabelBMFont* m_status = nullptr;
    CCMenuItemSpriteExtra* m_undoBtn = nullptr;

    bool init(GJGameLevel* level) {
        if (!Popup::init(320.f, 200.f)) return false;
        m_level = level;

        this->setTitle("Edit Level Jumps");

        auto subtitle = CCLabelBMFont::create(
            fmt::format("{} - {} attempts", level->m_levelName.c_str(), level->m_attempts.value()).c_str(),
            "bigFont.fnt"
        );
        subtitle->setScale(0.35f);
        m_mainLayer->addChildAtPosition(subtitle, Anchor::Center, ccp(0.f, 48.f));

        m_input = TextInput::create(220.f, "Jumps");
        m_input->setCommonFilter(CommonFilter::Uint);
        m_input->setMaxCharCount(10);
        m_input->setString(std::to_string(levelJumps(level)));
        m_input->setID("jumps-input"_spr);
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, ccp(0.f, 16.f));

        m_status = CCLabelBMFont::create("", "goldFont.fnt");
        m_status->setScale(0.4f);
        m_status->setID("status-label"_spr);
        m_mainLayer->addChildAtPosition(m_status, Anchor::Center, ccp(0.f, -18.f));

        auto menu = CCMenu::create();
        menu->setContentSize({280.f, 40.f});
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
        m_mainLayer->addChildAtPosition(menu, Anchor::Bottom, ccp(0.f, 34.f));

        // Only offer undo if this level has been overwritten before.
        m_undoBtn->setVisible(Mod::get()->getSavedValue<int>(undoKeyFor(level), -1) >= 0);

        return true;
    }

    void showStatus(std::string const& text) {
        m_status->setString(text.c_str());
    }

    void commit(int value) {
        writeJumps(m_level, value);
        int readBack = levelJumps(m_level);
        if (readBack == value) {
            showStatus(fmt::format("Jumps set to {}", readBack));
        } else {
            showStatus(fmt::format("Wrote {}, level reports {}", value, readBack));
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
                    "Set jumps for this level from <cy>{}</c> to <cg>{}</c>?",
                    levelJumps(m_level), target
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
        int previous = Mod::get()->getSavedValue<int>(undoKeyFor(m_level), -1);
        if (previous < 0) {
            showStatus("Nothing to undo");
            return;
        }
        writeJumps(m_level, previous);
        m_input->setString(std::to_string(levelJumps(m_level)));
        showStatus(fmt::format("Restored {}", levelJumps(m_level)));
    }

public:
    static JumpEditPopup* create(GJGameLevel* level) {
        auto ret = new JumpEditPopup();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// Both the downloaded-level page (LevelInfoLayer) and the created-level page
// (EditLevelLayer) get the same button, so the construction is shared. Each
// caller passes its own menu_selector, which has to name its own class.
static CCMenu* makeEditJumpsMenu(CCObject* target, SEL_MenuHandler selector) {
    auto sprite = CCSprite::createWithSpriteFrameName("GJ_plusBtn_001.png");
    if (!sprite) {
        log::warn("couldn't load GJ_plusBtn_001.png, skipping edit button");
        return nullptr;
    }
    sprite->setScale(0.6f);

    auto btn = CCMenuItemSpriteExtra::create(sprite, target, selector);
    btn->setID("edit-jumps-button"_spr);
    btn->setPosition(ccp(
        btn->getScaledContentSize().width / 2.f,
        btn->getScaledContentSize().height / 2.f
    ));

    auto menu = CCMenu::create();
    menu->setID("jump-editor-menu"_spr);
    menu->setContentSize(btn->getScaledContentSize());
    menu->addChild(btn);

    // Sits in the lower-left, near GD's own info button. Nudge with the two
    // offset settings if it collides with anything on your resolution.
    menu->setPosition(ccp(
        30.f + Mod::get()->getSettingValue<float>("button-offset-x"),
        70.f + Mod::get()->getSettingValue<float>("button-offset-y")
    ));

    return menu;
}

// Downloaded and official levels.
class $modify(JumpEditLevelInfoLayer, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        if (!level) return true;

        if (auto menu = makeEditJumpsMenu(
            this, menu_selector(JumpEditLevelInfoLayer::onEditJumps)
        )) {
            this->addChild(menu, 100);
        }
        return true;
    }

    void onEditJumps(CCObject*) {
        if (auto popup = JumpEditPopup::create(m_level)) {
            popup->show();
        }
    }
};

// PlayLayer works out the level's new jump total from a baseline captured
// before our edit, so left alone it writes the pre-edit number back. We let it
// run, then re-assert our own figure plus whatever this session actually added.
class $modify(JumpEditPlayLayer, PlayLayer) {
    void commitJumps() {
        auto level = m_level;
        if (!level) {
            PlayLayer::commitJumps();
            return;
        }

        auto targetKey = targetKeyFor(level);
        int target = Mod::get()->getSavedValue<int>(targetKey, -1);

        // Never edited by us: leave GD's behaviour completely alone.
        if (target < 0) {
            PlayLayer::commitJumps();
            return;
        }

        int before = levelJumps(level);
        int pending = m_uncommittedJumps;

        PlayLayer::commitJumps();

        int after = levelJumps(level);

        // m_uncommittedJumps is the session's own count and is the figure we
        // want. If it's already been consumed by the time we read it, fall back
        // to how much the original call moved the counter.
        int delta = pending > 0 ? pending : std::max(0, after - before);
        int corrected = target + delta;

        if (after != corrected) {
            level->m_jumps = corrected;
            // No GameManager::save() here - this runs on every death, and
            // flushing the whole save file each time would cause a hitch.
            GameLevelManager::sharedState()->saveLevel(level);
        }

        // Compound, so the next run builds on this total rather than the
        // number originally typed in.
        Mod::get()->setSavedValue<int>(targetKey, corrected);

        log::info(
            "commitJumps level {}: before={} pending={} after={} target={} -> {}",
            levelKey(level), before, pending, after, target, corrected
        );
    }
};

// Your own created levels.
class $modify(JumpEditEditLevelLayer, EditLevelLayer) {
    bool init(GJGameLevel* level) {
        if (!EditLevelLayer::init(level)) return false;
        if (!level) return true;

        if (auto menu = makeEditJumpsMenu(
            this, menu_selector(JumpEditEditLevelLayer::onEditJumps)
        )) {
            this->addChild(menu, 100);
        }
        return true;
    }

    void onEditJumps(CCObject*) {
        if (auto popup = JumpEditPopup::create(m_level)) {
            popup->show();
        }
    }
};
