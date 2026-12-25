#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <ctime>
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

static int saved(char const* key) {
    return Mod::get()->getSavedValue<int>(key, 0);
}

static void store(char const* key, int value) {
    Mod::get()->setSavedValue<int>(key, value);
}

// Guarda los tres ultimos records de la meta
static void syncBest(GJGameLevel* level) {
    int best = level->m_normalPercent.value();
    if (best <= saved("recent-c")) return;
    store("recent-a", saved("recent-b"));
    store("recent-b", saved("recent-c"));
    store("recent-c", best);
}

// Racha: dias seguidos jugando tu meta
static int today() {
    return static_cast<int>(std::time(nullptr) / 86400);
}

static int streak() {
    return today() - saved("last-day") <= 1 ? saved("streak") : 0;
}

static void markDay() {
    if (saved("last-day") == today()) return;
    store("streak", streak() + 1);
    store("last-day", today());
}

static void setGoal(GJGameLevel* level) {
    Mod::get()->setSavedValue<int>("goal-id", level->m_levelID.value());
    Mod::get()->setSavedValue<int>("tries", 0);
    store("recent-a", 0);
    store("recent-b", 0);
    store("recent-c", level->m_normalPercent.value());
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

static ccColor3B const CYAN = {35, 220, 255};
static ccColor3B const GREEN = {70, 240, 160};
static ccColor3B const RED = {255, 80, 120};
static ccColor3B const GRAY = {140, 155, 180};
static ccColor3B const WHITE = {255, 255, 255};
static ccColor3B const CARD = {18, 28, 50};

static void box(CCNode* parent, float x, float y, float w, float h, ccColor3B color) {
    auto sprite = CCScale9Sprite::create("square02b_001.png");
    sprite->setContentSize({w * 2.f, h * 2.f});
    sprite->setScale(0.5f);
    sprite->setColor(color);
    sprite->setAnchorPoint({0.f, 0.f});
    sprite->setPosition({x, y});
    parent->addChild(sprite);
}

static void text(CCNode* parent, std::string const& value, float x, float y, float scale, ccColor3B color, float maxWidth = 280.f) {
    auto label = CCLabelBMFont::create(value.c_str(), "bigFont.fnt");
    label->setAnchorPoint({0.f, 0.5f});
    label->setPosition({x, y});
    label->setColor(color);
    label->limitLabelWidth(maxWidth, scale, 0.1f);
    parent->addChild(label);
}

class HardestPopup : public Popup {
protected:
    CCNode* m_content = nullptr;
    CCMenuItemSpriteExtra* m_play = nullptr;
    CCMenuItemSpriteExtra* m_other = nullptr;

    CCMenuItemSpriteExtra* addButton(CCMenu* menu, char const* title, SEL_MenuHandler handler, float x, float y) {
        auto sprite = ButtonSprite::create(title);
        sprite->setScale(0.55f);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, handler);
        button->setPosition({x, y});
        menu->addChild(button);
        return button;
    }

    bool init() {
        if (!Popup::init(420.f, 260.f)) return false;
        m_bgSprite->setColor({12, 20, 38});

        m_content = CCNode::create();
        m_mainLayer->addChild(m_content);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu, 5);

        this->addButton(menu, "Jugar", menu_selector(HardestPopup::onPlayTab), 52.f, 190.f);
        this->addButton(menu, "Stats", menu_selector(HardestPopup::onStats), 52.f, 155.f);
        this->addButton(menu, "Ajustes", menu_selector(HardestPopup::onOptions), 52.f, 120.f);
        m_play = this->addButton(menu, "Ir al nivel", menu_selector(HardestPopup::onGo), 195.f, 24.f);
        m_other = this->addButton(menu, "Otro reto", menu_selector(HardestPopup::onOther), 320.f, 24.f);

        this->showGoal();
        return true;
    }

    void showGoal() {
        m_content->removeAllChildren();
        auto level = goal();
        if (level) syncBest(level);
        m_play->setVisible(level != nullptr);
        m_other->setVisible(true);

        box(m_content, 100.f, 176.f, 308.f, 58.f, CARD);
        text(m_content, "NIVEL ELEGIDO", 110.f, 222.f, 0.25f, GRAY);
        text(m_content, level ? std::string(level->m_levelName) : "Sin meta", 110.f, 203.f, 0.65f, WHITE, 190.f);
        text(m_content, level ? difficulty(score(level)) : "Toca Otro reto", 110.f, 185.f, 0.3f, RED);

        int best = level ? level->m_normalPercent.value() : 0;
        box(m_content, 100.f, 44.f, 308.f, 126.f, CARD);
        text(m_content, "MEJOR PROGRESO", 110.f, 158.f, 0.25f, GRAY);
        text(m_content, fmt::format("{}%", best), 110.f, 137.f, 0.7f, CYAN);
        box(m_content, 110.f, 108.f, 288.f, 10.f, {40, 52, 78});
        if (best > 0) box(m_content, 110.f, 108.f, std::max(10.f, 2.88f * best), 10.f, CYAN);

        float const xs[] = {110.f, 208.f, 306.f};
        for (float x : xs) box(m_content, x, 52.f, 92.f, 44.f, {26, 38, 64});
        text(m_content, "INTENTOS", 116.f, 86.f, 0.22f, GRAY);
        text(m_content, fmt::format("{}", saved("tries")), 116.f, 67.f, 0.45f, WHITE, 80.f);
        text(m_content, "RACHA (DIAS)", 214.f, 86.f, 0.22f, GRAY);
        text(m_content, fmt::format("x{}", streak()), 214.f, 67.f, 0.45f, GREEN, 80.f);
        text(m_content, "RECORDS", 312.f, 86.f, 0.22f, GRAY);
        auto show = [](int value) { return value ? fmt::format("{}%", value) : std::string("-"); };
        text(m_content, fmt::format("{}  {}  {}", show(saved("recent-a")), show(saved("recent-b")), show(saved("recent-c"))),
            312.f, 67.f, 0.3f, CYAN, 80.f);
    }

    void onPlayTab(CCObject*) {
        this->showGoal();
    }

    void onStats(CCObject*) {
        m_content->removeAllChildren();
        m_play->setVisible(false);
        m_other->setVisible(false);

        int done = 0;
        if (auto levels = savedLevels()) {
            for (auto level : CCArrayExt<GJGameLevel*>(levels)) {
                if (completed(level) && level->m_stars.value() > 0) done++;
            }
        }
        auto record = hardest();
        box(m_content, 100.f, 44.f, 308.f, 190.f, CARD);
        text(m_content, "TU HARDEST", 110.f, 210.f, 0.3f, GRAY);
        text(m_content, record ? describe(record) : std::string("Ninguno aun"), 110.f, 185.f, 0.5f, RED);
        text(m_content, "NIVELES SUPERADOS", 110.f, 140.f, 0.3f, GRAY);
        text(m_content, fmt::format("{}", done), 110.f, 112.f, 0.8f, GREEN);
    }

    void onOptions(CCObject*) {
        openSettingsPopup(Mod::get());
    }

    void onGo(CCObject*) {
        auto level = goal();
        if (!level) return;
        this->onClose(nullptr);
        CCDirector::get()->pushScene(CCTransitionFade::create(0.5f, LevelInfoLayer::scene(level, false)));
    }

    void onOther(CCObject*) {
        auto level = pickChallenge();
        if (!level) {
            FLAlertLayer::create("Mi Hardest", "Guarda niveles con estrellas que no hayas completado.", "OK")->show();
            return;
        }
        setGoal(level);
        this->showGoal();
    }

public:
    static HardestPopup* create() {
        auto popup = new HardestPopup();
        if (popup->init()) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }
};

class $modify(HardestMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;

        auto win = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        auto sprite = ButtonSprite::create("Hardest");
        sprite->setScale(0.6f);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(HardestMenu::onHardest));
        button->setPosition({50.f, win.height / 2});
        menu->addChild(button);
        this->addChild(menu, 10);
        return true;
    }

    void onHardest(CCObject*) {
        HardestPopup::create()->show();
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
        bool ready = false;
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

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (!this->isGoal()) return true;
        markDay();
        store("tries", saved("tries") + 1);
        m_fields->ready = true;
        if (!Mod::get()->getSettingValue<bool>("hud")) return true;

        auto label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setScale(0.3f);
        label->setOpacity(150);
        label->setAnchorPoint({0.f, 0.f});
        label->setPosition({5.f, 5.f});
        this->addChild(label, 1000);
        m_fields->label = label;

        this->updateLabel();
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        if (!m_fields->ready || !this->isGoal() || m_isPracticeMode) return;
        syncBest(m_level);
        Mod::get()->setSavedValue<int>("tries", Mod::get()->getSavedValue<int>("tries", 0) + 1);
        this->updateLabel();
    }

    void levelComplete() {
        bool won = this->isGoal() && !m_isPracticeMode && !m_isTestMode;
        PlayLayer::levelComplete();
        if (won) {
            syncBest(m_level);
            Mod::get()->setSavedValue<int>("goal-id", 0);
            Notification::create("NUEVO RETO SUPERADO", NotificationIcon::Success, 4.f)->show();
        }
    }
};
