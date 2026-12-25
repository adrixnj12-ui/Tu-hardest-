#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <random>

using namespace geode::prelude;

// Dificultad: estrellas; los demons van de 10 (easy) a 14 (extreme)
static int score(GJGameLevel* level) {
    int stars = level->m_stars.value();
    if (stars < 10) return stars;
    switch (level->m_demonDifficulty) {
        case 3: return 10;
        case 4: return 11;
        case 5: return 13;
        case 6: return 14;
        default: return 12;
    }
}

static std::string difficulty(int value) {
    char const* demons[] = {"Easy Demon", "Medium Demon", "Hard Demon", "Insane Demon", "Extreme Demon"};
    if (value >= 10) return demons[value - 10];
    return fmt::format("{} estrellas", value);
}

static bool completed(GJGameLevel* level) {
    return level->m_normalPercent.value() >= 100;
}

static CCArray* savedLevels() {
    return GameLevelManager::get()->getSavedLevels(false, 0);
}

static GJGameLevel* hardest() {
    GJGameLevel* best = nullptr;
    auto levels = savedLevels();
    if (!levels) return nullptr;
    for (auto level : CCArrayExt<GJGameLevel*>(levels)) {
        if (completed(level) && level->m_stars.value() > 0 && (!best || score(level) > score(best))) {
            best = level;
        }
    }
    return best;
}

static GJGameLevel* goal() {
    int id = Mod::get()->getSavedValue<int>("goal-id", 0);
    return id ? GameLevelManager::get()->getSavedLevel(id) : nullptr;
}

static void setGoal(GJGameLevel* level) {
    Mod::get()->setSavedValue<int>("goal-id", level->m_levelID.value());
    Mod::get()->setSavedValue<int>("tries", 0);
}

// El reto mas cercano por encima de tu hardest (o del mismo nivel si no hay)
static GJGameLevel* pickChallenge() {
    auto record = hardest();
    int base = record ? score(record) : 0;
    auto current = goal();
    std::vector<GJGameLevel*> options;
    int target = 100;
    auto levels = savedLevels();
    if (!levels) return nullptr;

    for (auto level : CCArrayExt<GJGameLevel*>(levels)) {
        if (completed(level) || level == current || level->m_stars.value() <= 0) continue;
        int value = score(level);
        if (value < base) continue;
        int rank = value == base ? 50 : value;
        if (rank < target) {
            target = rank;
            options.clear();
        }
        if (rank == target) options.push_back(level);
    }
    if (options.empty()) return nullptr;
    static std::mt19937 random{std::random_device{}()};
    return options[std::uniform_int_distribution<size_t>(0, options.size() - 1)(random)];
}

static std::string describe(GJGameLevel* level) {
    return fmt::format("{} ({})", std::string(level->m_levelName), difficulty(score(level)));
}

class $modify(HardestMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;

        auto win = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});

        auto addButton = [&](char const* text, SEL_MenuHandler handler, float y) {
            auto sprite = ButtonSprite::create(text);
            sprite->setScale(0.6f);
            auto button = CCMenuItemSpriteExtra::create(sprite, this, handler);
            button->setPosition({50.f, y});
            menu->addChild(button);
        };
        addButton("Hardest", menu_selector(HardestMenu::onHardest), win.height / 2 + 20.f);
        addButton("Retar", menu_selector(HardestMenu::onChallenge), win.height / 2 - 20.f);

        this->addChild(menu, 10);
        return true;
    }

    void onHardest(CCObject*) {
        auto record = hardest();
        auto target = goal();
        std::string text = "Hardest: " + (record ? describe(record) : std::string("ninguno aun"));
        if (target) {
            text += fmt::format(
                "\nMeta: {}\nMejor: {}%  Intentos: {}",
                describe(target), target->m_normalPercent.value(), Mod::get()->getSavedValue<int>("tries", 0)
            );
        }
        else text += "\nSin meta. Toca Retar.";
        FLAlertLayer::create("Mi Hardest", text, "OK")->show();
    }

    void onChallenge(CCObject*) {
        auto level = pickChallenge();
        if (!level) {
            FLAlertLayer::create("Mi Hardest", "Guarda niveles con estrellas que no hayas completado.", "OK")->show();
            return;
        }
        setGoal(level);
        CCDirector::get()->pushScene(CCTransitionFade::create(0.5f, LevelInfoLayer::scene(level, false)));
    }
};

class $modify(HardestInfo, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;

        auto win = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        auto sprite = ButtonSprite::create("Meta");
        sprite->setScale(0.6f);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(HardestInfo::onGoal));
        button->setPosition({win.width - 40.f, win.height / 2 + 70.f});
        menu->addChild(button);
        this->addChild(menu, 10);
        return true;
    }

    void onGoal(CCObject*) {
        setGoal(m_level);
        Notification::create("Nueva meta guardada", NotificationIcon::Success)->show();
    }
};

class $modify(HardestPlay, PlayLayer) {
    struct Fields {
        CCLabelBMFont* label = nullptr;
    };

    bool isGoal() {
        return m_level && m_level->m_levelID.value() != 0
            && m_level->m_levelID.value() == Mod::get()->getSavedValue<int>("goal-id", 0);
    }

    void updateLabel() {
        if (!m_fields->label) return;
        auto text = fmt::format(
            "META  Mejor {}%  Intento {}",
            m_level->m_normalPercent.value(), Mod::get()->getSavedValue<int>("tries", 0)
        );
        m_fields->label->setString(text.c_str());
    }

    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;
        if (!this->isGoal()) return true;

        auto label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setScale(0.3f);
        label->setOpacity(150);
        label->setAnchorPoint({0.f, 0.f});
        label->setPosition({5.f, 5.f});
        this->addChild(label, 1000);
        m_fields->label = label;

        Mod::get()->setSavedValue<int>("tries", Mod::get()->getSavedValue<int>("tries", 0) + 1);
        this->updateLabel();
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        if (!m_fields->label || m_isPracticeMode) return;
        Mod::get()->setSavedValue<int>("tries", Mod::get()->getSavedValue<int>("tries", 0) + 1);
        this->updateLabel();
    }

    void levelComplete() {
        bool won = this->isGoal() && !m_isPracticeMode && !m_isTestMode;
        PlayLayer::levelComplete();
        if (won) {
            Mod::get()->setSavedValue<int>("goal-id", 0);
            Notification::create("NUEVO RETO SUPERADO", NotificationIcon::Success, 4.f)->show();
        }
    }
};
