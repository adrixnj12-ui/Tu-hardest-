#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <ctime>
#include <matjson/std.hpp>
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

static int slot() {
    return std::clamp(Mod::get()->getSavedValue<int>("slot", 0), 0, 2);
}

// Los datos de cada meta se guardan aparte; la meta 1 conserva los que ya tenias
static std::string key(std::string const& name) {
    static std::vector<std::string> const perGoal = {
        "goal-id", "tries", "recent-a", "recent-b", "recent-c",
        "seconds", "zones", "target", "target-day"
    };
    if (slot() == 0 || std::find(perGoal.begin(), perGoal.end(), name) == perGoal.end()) return name;
    return fmt::format("m{}-{}", slot(), name);
}

static GJGameLevel* goal() {
    int id = Mod::get()->getSavedValue<int>(key("goal-id"), 0);
    return id ? GameLevelManager::get()->getSavedLevel(id) : nullptr;
}

static int saved(char const* name) {
    return Mod::get()->getSavedValue<int>(key(name), 0);
}

static void store(char const* name, int value) {
    Mod::get()->setSavedValue<int>(key(name), value);
}

using Numbers = std::vector<int>;
using Lines = std::vector<std::string>;

static Numbers numbers(char const* name) {
    return Mod::get()->getSavedValue<Numbers>(key(name), Numbers{});
}

static std::string duration(int seconds) {
    return fmt::format("{}h {}m {}s", seconds / 3600, seconds / 60 % 60, seconds % 60);
}

static void addHistory(GJGameLevel* level) {
    auto history = Mod::get()->getSavedValue<Lines>("history", Lines{});
    std::time_t now = std::time(nullptr);
    std::tm date = *std::localtime(&now);
    history.push_back(fmt::format(
        "{}  |  {} int.  |  {:02}/{:02}/{}",
        std::string(level->m_levelName), Mod::get()->getSavedValue<int>(key("tries"), 0),
        date.tm_mday, date.tm_mon + 1, date.tm_year + 1900
    ));
    if (history.size() > 30) history.erase(history.begin());
    Mod::get()->setSavedValue<Lines>("history", history);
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

static int dayTarget(GJGameLevel* level) {
    if (saved("target-day") != today()) {
        store("target-day", today());
        store("target", std::min(100, level->m_normalPercent.value() + 5));
    }
    return saved("target");
}

static void setGoal(GJGameLevel* level) {
    store("target-day", 0);
    Mod::get()->setSavedValue<int>(key("goal-id"), level->m_levelID.value());
    Mod::get()->setSavedValue<int>(key("tries"), 0);
    store("recent-a", 0);
    store("recent-b", 0);
    store("seconds", 0);
    Mod::get()->setSavedValue<Numbers>(key("zones"), Numbers(10, 0));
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

// Todos los botones usan las mismas tarjetas oscuras del panel
static CCNode* makeButton(char const* title, float width = 78.f, float height = 30.f) {
    auto node = CCNode::create();
    node->setContentSize({width, height});
    node->setAnchorPoint({0.5f, 0.5f});

    auto part = [&](float inset, ccColor3B color) {
        auto sprite = CCScale9Sprite::create("square02b_001.png");
        sprite->setContentSize({(width - inset * 2.f) * 2.f, (height - inset * 2.f) * 2.f});
        sprite->setScale(0.5f);
        sprite->setColor(color);
        sprite->setPosition({width / 2.f, height / 2.f});
        node->addChild(sprite);
        return sprite;
    };
    part(0.f, {55, 78, 125});
    part(1.f, {18, 28, 50})->setTag(1);

    auto label = CCLabelBMFont::create(title, "bigFont.fnt");
    label->setPosition({width / 2.f, height / 2.f + 1.f});
    label->limitLabelWidth(width - 10.f, 0.4f, 0.1f);
    label->setTag(2);
    node->addChild(label, 1);
    return node;
}

// Marca en cian la pestana abierta
static void setActive(CCNode* button, bool active) {
    if (auto back = static_cast<CCScale9Sprite*>(button->getChildByTag(1))) {
        back->setColor(active ? ccColor3B{35, 220, 255} : ccColor3B{18, 28, 50});
    }
    if (auto label = static_cast<CCLabelBMFont*>(button->getChildByTag(2))) {
        label->setColor(active ? ccColor3B{8, 14, 28} : ccColor3B{255, 255, 255});
    }
}

// La cara de dificultad original del juego
static CCNode* difficultyFace(GJGameLevel* level) {
    int stars = level->m_stars.value();
    int face = 0;
    if (stars >= 10) {
        switch (level->m_demonDifficulty) {
            case 3: face = 7; break;
            case 4: face = 8; break;
            case 5: face = 9; break;
            case 6: face = 10; break;
            default: face = 6; break;
        }
    }
    else if (stars == 1) face = -1;
    else if (stars <= 3) face = stars - 1;
    else face = stars / 2 + 1;

    auto sprite = GJDifficultySprite::create(face, GJDifficultyName::Short);
    int state = level->m_isEpic > 0 ? level->m_isEpic + 1 : (level->m_featured > 0 ? 1 : 0);
    sprite->updateFeatureState(static_cast<GJFeatureState>(state));
    return sprite;
}

class HardestPopup : public Popup {
protected:
    CCNode* m_content = nullptr;
    std::vector<CCNode*> m_tabs;
    CCMenuItemSpriteExtra* m_play = nullptr;
    CCMenuItemSpriteExtra* m_other = nullptr;
    CCMenuItemSpriteExtra* m_change = nullptr;

    CCMenuItemSpriteExtra* addButton(CCMenu* menu, char const* title, SEL_MenuHandler handler, float x, float y, float width = 78.f) {
        auto button = CCMenuItemSpriteExtra::create(makeButton(title, width), this, handler);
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

        auto tab = [&](char const* title, SEL_MenuHandler handler, float y) {
            auto button = this->addButton(menu, title, handler, 52.f, y);
            m_tabs.push_back(static_cast<CCNode*>(button->getNormalImage()));
        };
        tab("Jugar", menu_selector(HardestPopup::onPlayTab), 215.f);
        tab("Stats", menu_selector(HardestPopup::onStats), 177.f);
        tab("Zonas", menu_selector(HardestPopup::onZones), 139.f);
        tab("Historial", menu_selector(HardestPopup::onHistory), 101.f);
        this->addButton(menu, "Ajustes", menu_selector(HardestPopup::onOptions), 52.f, 63.f);
        m_change = this->addButton(menu, "Cambiar", menu_selector(HardestPopup::onSlot), 149.f, 24.f, 96.f);
        m_play = this->addButton(menu, "Ir al nivel", menu_selector(HardestPopup::onGo), 254.f, 24.f, 96.f);
        m_other = this->addButton(menu, "Otro reto", menu_selector(HardestPopup::onOther), 359.f, 24.f, 96.f);

        this->showGoal();
        return true;
    }

    void select(size_t index) {
        for (size_t i = 0; i < m_tabs.size(); i++) setActive(m_tabs[i], i == index);
    }

    void showGoal() {
        this->select(0);
        m_content->removeAllChildren();
        auto level = goal();
        if (level) syncBest(level);
        m_play->setVisible(level != nullptr);
        m_other->setVisible(true);
        m_change->setVisible(true);

        box(m_content, 100.f, 176.f, 308.f, 58.f, CARD);
        text(m_content, fmt::format("META {} DE 3", slot() + 1), 110.f, 222.f, 0.25f, GRAY);
        if (level) {
            auto face = difficultyFace(level);
            face->setScale(0.65f);
            face->setPosition({375.f, 208.f});
            m_content->addChild(face);
        }
        text(m_content, level ? std::string(level->m_levelName) : "Sin meta", 110.f, 203.f, 0.65f, WHITE, 190.f);
        text(m_content, level ? difficulty(score(level)) : "Toca Otro reto", 110.f, 185.f, 0.3f, RED);

        int best = level ? level->m_normalPercent.value() : 0;
        box(m_content, 100.f, 44.f, 308.f, 126.f, CARD);
        text(m_content, "MEJOR PROGRESO", 110.f, 158.f, 0.25f, GRAY);
        text(m_content, fmt::format("{}%", best), 110.f, 137.f, 0.7f, CYAN);
        if (level) {
            int target = dayTarget(level);
            text(m_content, best >= target ? std::string("Objetivo de hoy cumplido") : fmt::format("Hoy: llega al {}%", target),
                210.f, 137.f, 0.3f, GREEN, 188.f);
        }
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

    void onSlot(CCObject*) {
        Mod::get()->setSavedValue<int>("slot", (slot() + 1) % 3);
        this->showGoal();
    }

    void onPlayTab(CCObject*) {
        this->showGoal();
    }

    void beginTab() {
        m_content->removeAllChildren();
        m_play->setVisible(false);
        m_other->setVisible(false);
        m_change->setVisible(false);
        box(m_content, 100.f, 44.f, 308.f, 190.f, CARD);
    }

    // Barras con su valor arriba
    void bars(Numbers const& values, int top, int highlight) {
        float step = 288.f / std::max<size_t>(values.size(), 1);
        for (size_t i = 0; i < values.size(); i++) {
            float x = 110.f + step * i;
            float height = std::max(2.f, 120.f * values[i] / std::max(top, 1));
            box(m_content, x, 80.f, step - 3.f, height, static_cast<int>(i) == highlight ? RED : CYAN);
            text(m_content, fmt::format("{}", values[i]), x, 88.f + height, 0.22f, WHITE, step - 3.f);
        }
    }

    void onZones(CCObject*) {
        this->beginTab();
        this->select(2);
        text(m_content, "MUERTES POR ZONA", 110.f, 220.f, 0.3f, GRAY);
        auto zones = numbers("zones");
        zones.resize(10, 0);
        auto worst = std::max_element(zones.begin(), zones.end());
        if (*worst == 0) {
            text(m_content, "Aun no hay muertes en tu meta", 110.f, 130.f, 0.35f, WHITE);
            return;
        }
        int index = static_cast<int>(worst - zones.begin());
        this->bars(zones, *worst, index);
        for (int i = 0; i < 10; i++) {
            text(m_content, fmt::format("{}", i * 10), 110.f + 28.8f * i, 70.f, 0.2f, GRAY, 25.f);
        }
        text(m_content, fmt::format("Practica del {}% al {}%", index * 10, index * 10 + 10), 110.f, 55.f, 0.3f, RED);
    }

    void onHistory(CCObject*) {
        this->beginTab();
        this->select(3);
        text(m_content, "HARDESTS SUPERADOS", 110.f, 220.f, 0.3f, GRAY);
        auto history = Mod::get()->getSavedValue<Lines>("history", Lines{});
        if (history.empty()) text(m_content, "Todavia ninguno", 110.f, 130.f, 0.35f, WHITE);
        float y = 195.f;
        for (auto it = history.rbegin(); it != history.rend() && y > 55.f; ++it, y -= 22.f) {
            text(m_content, *it, 110.f, y, 0.3f, WHITE, 288.f);
        }
    }

    void onStats(CCObject*) {
        this->select(1);
        m_content->removeAllChildren();
        m_play->setVisible(false);
        m_other->setVisible(false);
        m_change->setVisible(false);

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
        text(m_content, fmt::format("{}", done), 110.f, 115.f, 0.7f, GREEN);
        text(m_content, "TIEMPO EN LA META", 110.f, 85.f, 0.3f, GRAY);
        text(m_content, duration(saved("seconds")), 110.f, 62.f, 0.5f, CYAN);
    }

    void onOptions(CCObject*) {
        createQuickPopup("Boton H", "Tamano, opacidad, letra y bloqueo estan en los ajustes.",
            "Centrar", "Ajustes", [](auto, bool settings) {
                if (settings) {
                    openSettingsPopup(Mod::get());
                    return;
                }
                auto win = CCDirector::get()->getWinSize();
                Mod::get()->setSavedValue<double>("button-x", 40.0);
                Mod::get()->setSavedValue<double>("button-y", win.height / 2);
                Mod::get()->setSavedValue<int>("button-reset", 1);
            });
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

// Boton circular: se arrastra para moverlo y se toca para abrir el panel
class FloatingButton : public CCLayer {
protected:
    CCNode* m_icon = nullptr;
    CCDrawNode* m_circle = nullptr;
    CCLabelBMFont* m_letter = nullptr;
    CCPoint m_start;
    CCPoint m_offset;
    bool m_moved = false;
    bool m_pressed = false;
    float m_size = 1.f;
    int m_opacity = -1;

    bool init() override {
        if (!CCLayer::init()) return false;

        m_icon = CCNode::create();
        m_circle = CCDrawNode::create();
        m_circle->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
        m_icon->addChild(m_circle);
        m_letter = CCLabelBMFont::create("H", "bigFont.fnt");
        m_letter->setScale(0.7f);
        m_icon->addChild(m_letter, 1);
        this->addChild(m_icon);
        this->loadPosition();
        this->refresh();
        this->scheduleUpdate();

        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchPriority(-200);
        this->setTouchEnabled(true);
        return true;
    }

    void loadPosition() {
        auto win = CCDirector::get()->getWinSize();
        m_icon->setPosition({
            static_cast<float>(Mod::get()->getSavedValue<double>("button-x", 40.0)),
            static_cast<float>(Mod::get()->getSavedValue<double>("button-y", win.height / 2))
        });
    }

    // Aplica al momento los cambios de los ajustes
    void refresh() {
        m_size = static_cast<float>(Mod::get()->getSettingValue<double>("button-size"));
        m_icon->setScale(m_pressed ? m_size * 0.9f : m_size);

        auto letter = Mod::get()->getSettingValue<std::string>("button-letter");
        m_letter->setString(letter.substr(0, 2).c_str());

        int opacity = static_cast<int>(Mod::get()->getSettingValue<int64_t>("button-opacity"));
        if (opacity == m_opacity) return;
        m_opacity = opacity;
        float alpha = opacity / 100.f;
        m_circle->clear();
        m_circle->drawDot({0.f, 0.f}, 22.f, {0.8f, 0.8f, 0.8f, alpha});
        m_circle->drawDot({0.f, 0.f}, 19.5f, {0.32f, 0.33f, 0.36f, alpha});
        m_letter->setOpacity(static_cast<GLubyte>(255 * alpha));
    }

    void update(float) override {
        this->refresh();
        if (Mod::get()->getSavedValue<int>("button-reset", 0)) {
            Mod::get()->setSavedValue<int>("button-reset", 0);
            this->loadPosition();
        }
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        auto point = touch->getLocation();
        if (ccpDistance(point, m_icon->getPosition()) > 24.f * m_size) return false;
        m_start = point;
        m_offset = m_icon->getPosition() - point;
        m_moved = false;
        m_pressed = true;
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (Mod::get()->getSettingValue<bool>("button-lock")) return;
        auto point = touch->getLocation();
        if (ccpDistance(point, m_start) > 8.f) m_moved = true;
        if (!m_moved) return;
        auto win = CCDirector::get()->getWinSize();
        auto target = point + m_offset;
        float margin = 22.f * m_size;
        m_icon->setPosition({
            std::clamp(target.x, margin, win.width - margin),
            std::clamp(target.y, margin, win.height - margin)
        });
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override {
        m_pressed = false;
        if (!m_moved) {
            HardestPopup::create()->show();
            return;
        }
        Mod::get()->setSavedValue<double>("button-x", m_icon->getPositionX());
        Mod::get()->setSavedValue<double>("button-y", m_icon->getPositionY());
    }

    void ccTouchCancelled(CCTouch*, CCEvent*) override {
        m_pressed = false;
    }

public:
    static FloatingButton* create() {
        auto button = new FloatingButton();
        if (button->init()) {
            button->autorelease();
            return button;
        }
        delete button;
        return nullptr;
    }
};

class $modify(MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        this->addChild(FloatingButton::create(), 100);
        return true;
    }
};

class $modify(HardestInfo, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;

        auto win = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        auto button = CCMenuItemSpriteExtra::create(makeButton("Meta", 70.f), this, menu_selector(HardestInfo::onGoal));
        button->setPosition({win.width - 48.f, win.height / 2 + 70.f});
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
        bool died = false;
        bool targetDone = false;
        int best = 0;
        float time = 0.f;
    };

    void flushTime() {
        int whole = static_cast<int>(m_fields->time);
        if (whole <= 0) return;
        store("seconds", saved("seconds") + whole);
        m_fields->time -= whole;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (m_fields->ready && this->isGoal()) m_fields->time += dt;
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        int percent = m_fields->ready ? this->getCurrentPercentInt() : 0;
        PlayLayer::destroyPlayer(player, object);
        if (!m_fields->ready || m_fields->died || object == m_anticheatSpike) return;
        if (!player || !player->m_isDead || !this->isGoal() || m_isPracticeMode || m_isTestMode) return;
        m_fields->died = true;
        this->celebrate(percent);
        auto zones = numbers("zones");
        zones.resize(10, 0);
        zones[std::clamp(percent / 10, 0, 9)]++;
        Mod::get()->setSavedValue<Numbers>(key("zones"), zones);
    }

    void celebrate(int percent) {
        if (percent > m_fields->best) {
            m_fields->best = percent;
            FMODAudioEngine::sharedEngine()->playEffect("highscoreGet02.ogg");
            Notification::create(fmt::format("NUEVO RECORD {}%", percent), NotificationIcon::Success, 2.f)->show();
        }
        if (!m_fields->targetDone && percent >= saved("target")) {
            m_fields->targetDone = true;
            Notification::create("Objetivo de hoy cumplido", NotificationIcon::Success, 2.f)->show();
        }
    }

    void onQuit() {
        if (m_fields->ready && this->isGoal()) {
            this->flushTime();
            syncBest(m_level);
        }
        PlayLayer::onQuit();
    }

    bool isGoal() {
        return m_level && m_level->m_levelID.value() != 0
            && m_level->m_levelID.value() == Mod::get()->getSavedValue<int>(key("goal-id"), 0);
    }

    void updateLabel() {
        if (!m_fields->label) return;
        auto text = fmt::format(
            "META  Mejor {}%  Intento {}  Hoy {}%",
            m_level->m_normalPercent.value(), Mod::get()->getSavedValue<int>(key("tries"), 0), saved("target")
        );
        m_fields->label->setString(text.c_str());
    }

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        // Si el nivel es una de las 3 metas, se activa esa
        int previous = slot();
        bool found = false;
        for (int i = 0; i < 3 && !found; i++) {
            Mod::get()->setSavedValue<int>("slot", i);
            found = this->isGoal();
        }
        if (!found) {
            Mod::get()->setSavedValue<int>("slot", previous);
            return true;
        }
        m_fields->best = m_level->m_normalPercent.value();
        m_fields->targetDone = m_fields->best >= dayTarget(m_level);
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
        m_fields->died = false;
        this->flushTime();
        if (!m_fields->ready || !this->isGoal() || m_isPracticeMode) return;
        syncBest(m_level);
        Mod::get()->setSavedValue<int>(key("tries"), Mod::get()->getSavedValue<int>(key("tries"), 0) + 1);
        this->updateLabel();
    }

    void levelComplete() {
        bool won = this->isGoal() && !m_isPracticeMode && !m_isTestMode;
        PlayLayer::levelComplete();
        if (won) {
            syncBest(m_level);
            this->flushTime();
            addHistory(m_level);
            Mod::get()->setSavedValue<int>(key("goal-id"), 0);
            Notification::create("NUEVO RETO SUPERADO", NotificationIcon::Success, 4.f)->show();
        }
    }
};
