#include <Geode/Geode.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Border.hpp>
#include <chrono>

using namespace geode::prelude;

struct TrashedLevel {
    std::string id;
    std::string name;
    std::string description;
    std::string levelString;
    int songID;
    int audioTrack;
    int version;
    int objects;
    int64_t deletedTimestamp;
};

template <>
struct matjson::Serialize<TrashedLevel> {
    static Result<TrashedLevel> fromJson(matjson::Value const& value) {
        int64_t ts = value["deletedTimestamp"].asInt().unwrapOr(0);
        if (ts == 0 && value.contains("deletedAt")) {
            auto str = value["deletedAt"].asString().unwrapOr("0");
            ts = geode::utils::numFromString<int64_t>(str).unwrapOr(0);
        }
        return Ok(TrashedLevel{
            .id = value["id"].asString().unwrapOr(""),
            .name = value["name"].asString().unwrapOr("Unnamed"),
            .description = value["description"].asString().unwrapOr(""),
            .levelString = value["levelString"].asString().unwrapOr(""),
            .songID = static_cast<int>(value["songID"].asInt().unwrapOr(0)),
            .audioTrack = static_cast<int>(value["audioTrack"].asInt().unwrapOr(0)),
            .version = static_cast<int>(value["version"].asInt().unwrapOr(1)),
            .objects = static_cast<int>(value["objects"].asInt().unwrapOr(0)),
            .deletedTimestamp = ts
        });
    }

    static matjson::Value toJson(TrashedLevel const& value) {
        return matjson::makeObject({
            {"id", value.id},
            {"name", value.name},
            {"description", value.description},
            {"levelString", value.levelString},
            {"songID", value.songID},
            {"audioTrack", value.audioTrack},
            {"version", value.version},
            {"objects", value.objects},
            {"deletedTimestamp", value.deletedTimestamp}
        });
    }
};

class TrashManager {
public:
    static asp::fs::Path getTrashFilePath() {
        return Mod::get()->getSaveDir() / "trash_levels.json";
    }

    static int64_t getNowMs() {
        auto now = std::chrono::system_clock::now();
        return std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    }

    static std::vector<TrashedLevel> loadTrash() {
        auto path = getTrashFilePath();
        if (!path.exists()) {
            return {};
        }
        auto data = file::readJson(path);
        if (!data) return {};
        auto levels = data.unwrap().as<std::vector<TrashedLevel>>().unwrapOr(std::vector<TrashedLevel>{});

        bool autoDelete = Mod::get()->getSettingValue<bool>("auto-delete");
        if (autoDelete && !levels.empty()) {
            int64_t days = Mod::get()->getSettingValue<int64_t>("auto-delete-days");
            int64_t maxAgeMs = days * 24LL * 60LL * 60LL * 1000LL;
            int64_t nowMs = getNowMs();

            size_t beforeCount = levels.size();
            std::erase_if(levels, [&](TrashedLevel const& item) {
                return item.deletedTimestamp > 0 && (nowMs - item.deletedTimestamp) >= maxAgeMs;
            });

            if (levels.size() != beforeCount) {
                saveTrash(levels);
            }
        }

        return levels;
    }

    static void saveTrash(std::vector<TrashedLevel> const& levels) {
        auto path = getTrashFilePath();
        (void)file::writeString(path, matjson::Value(levels).dump());
    }

    static void addLevelToTrash(GJGameLevel* level) {
        if (!level) return;

        static GJGameLevel* lastDeletedPtr = nullptr;
        static int64_t lastDeletedTime = 0;
        int64_t timestamp = getNowMs();

        if (level == lastDeletedPtr && (timestamp - lastDeletedTime) < 2000) {
            return;
        }
        lastDeletedPtr = level;
        lastDeletedTime = timestamp;

        auto levels = loadTrash();

        TrashedLevel item;
        item.id = fmt::format("{}_{}", level->m_levelName, timestamp);
        item.name = level->m_levelName;
        item.description = level->m_levelDesc;
        item.levelString = level->m_levelString;
        item.songID = level->m_songID;
        item.audioTrack = level->m_audioTrack;
        item.version = level->m_levelVersion;
        item.objects = level->m_objectCount;
        item.deletedTimestamp = timestamp;

        levels.insert(levels.begin(), item);
        saveTrash(levels);
    }

    static void restoreLevel(TrashedLevel const& item) {
        auto newLevel = GameLevelManager::sharedState()->createNewLevel();
        newLevel->m_levelName = item.name;
        newLevel->m_levelDesc = item.description;
        newLevel->m_levelString = item.levelString;
        newLevel->m_songID = item.songID;
        newLevel->m_audioTrack = item.audioTrack;
        newLevel->m_levelVersion = item.version;
        newLevel->m_objectCount = item.objects;

        removeFromTrash(item.id);
    }

    static void removeFromTrash(std::string const& id) {
        auto levels = loadTrash();
        std::erase_if(levels, [&](TrashedLevel const& item) {
            return item.id == id;
        });
        saveTrash(levels);
    }

    static void clearAll() {
        saveTrash({});
    }
};

class TrashPopup : public geode::Popup {
protected:
    ScrollLayer* m_scrollLayer = nullptr;
    CCLabelBMFont* m_emptyLabel = nullptr;
    CCMenuItemSpriteExtra* m_clearAllBtn = nullptr;

    bool init() {
        if (!Popup::init(380.f, 240.f)) return false;

        this->setTitle("Lixeira de Leveis");

        auto clearSpr = ButtonSprite::create("Esvaziar", "goldFont.fnt", "GJ_button_06.png", 0.7f);
        clearSpr->setScale(0.55f);
        m_clearAllBtn = CCMenuItemSpriteExtra::create(
            clearSpr, this, menu_selector(TrashPopup::onClearAll)
        );
        m_clearAllBtn->setPosition({328.f, 215.f});
        m_buttonMenu->addChild(m_clearAllBtn);

        m_scrollLayer = ScrollLayer::create({340.f, 175.f});

        auto border = geode::Border::create(m_scrollLayer, {0, 0, 0, 110}, {340.f, 175.f});
        border->setPosition({20.f, 18.f});
        m_mainLayer->addChild(border);

        m_emptyLabel = CCLabelBMFont::create("A lixeira esta vazia.", "bigFont.fnt");
        m_emptyLabel->setScale(0.45f);
        m_emptyLabel->setPosition({170.f, 88.f});
        border->addChild(m_emptyLabel);

        refreshList();
        return true;
    }

    void refreshList() {
        m_scrollLayer->m_contentLayer->removeAllChildren();
        auto levels = TrashManager::loadTrash();

        bool isEmpty = levels.empty();
        m_emptyLabel->setVisible(isEmpty);
        if (m_clearAllBtn) {
            m_clearAllBtn->setVisible(!isEmpty);
        }
        if (isEmpty) return;

        bool autoDelete = Mod::get()->getSettingValue<bool>("auto-delete");
        int64_t maxDays = Mod::get()->getSettingValue<int64_t>("auto-delete-days");
        int64_t nowMs = TrashManager::getNowMs();

        float itemHeight = 44.f;
        float totalHeight = std::max(175.f, levels.size() * itemHeight);
        m_scrollLayer->m_contentLayer->setContentSize({340.f, totalHeight});

        for (size_t i = 0; i < levels.size(); ++i) {
            auto const& item = levels[i];
            float yPos = totalHeight - (i + 1) * itemHeight;

            auto cell = CCLayerColor::create(
                (i % 2 == 0) ? ccColor4B{40, 40, 40, 140} : ccColor4B{25, 25, 25, 140},
                340.f, itemHeight - 2.f
            );
            cell->setPosition({0.f, yPos});

            auto nameLabel = CCLabelBMFont::create(item.name.c_str(), "bigFont.fnt");
            nameLabel->setScale(0.45f);
            nameLabel->setAnchorPoint({0.f, 0.5f});
            nameLabel->setPosition({10.f, autoDelete ? 27.f : (itemHeight / 2.f)});
            nameLabel->limitLabelWidth(170.f, 0.45f, 0.1f);
            cell->addChild(nameLabel);

            if (autoDelete && item.deletedTimestamp > 0) {
                int64_t elapsedDays = (nowMs - item.deletedTimestamp) / (24LL * 60LL * 60LL * 1000LL);
                int64_t remaining = std::max<int64_t>(1, maxDays - elapsedDays);
                auto infoText = fmt::format("Expira em {} dia(s)", remaining);
                auto infoLabel = CCLabelBMFont::create(infoText.c_str(), "goldFont.fnt");
                infoLabel->setScale(0.32f);
                infoLabel->setAnchorPoint({0.f, 0.5f});
                infoLabel->setPosition({10.f, 11.f});
                cell->addChild(infoLabel);
            }

            auto menu = CCMenu::create();
            menu->setPosition({0.f, 0.f});
            cell->addChild(menu);

            auto restoreSpr = ButtonSprite::create("Restaurar", "goldFont.fnt", "GJ_button_01.png", 0.7f);
            restoreSpr->setScale(0.55f);
            auto restoreBtn = CCMenuItemSpriteExtra::create(
                restoreSpr, this, menu_selector(TrashPopup::onRestore)
            );
            restoreBtn->setPosition({245.f, itemHeight / 2.f});
            restoreBtn->setID(item.id);
            menu->addChild(restoreBtn);

            auto delSpr = CCSprite::createWithSpriteFrameName("GJ_trashBtn_001.png");
            delSpr->setScale(0.65f);
            auto delBtn = CCMenuItemSpriteExtra::create(
                delSpr, this, menu_selector(TrashPopup::onDeletePermanent)
            );
            delBtn->setPosition({315.f, itemHeight / 2.f});
            delBtn->setID(item.id);
            menu->addChild(delBtn);

            m_scrollLayer->m_contentLayer->addChild(cell);
        }

        m_scrollLayer->moveToTop();
    }

    void onRestore(CCObject* sender) {
        auto id = static_cast<CCNode*>(sender)->getID();
        auto levels = TrashManager::loadTrash();
        for (auto const& item : levels) {
            if (item.id == id) {
                TrashManager::restoreLevel(item);
                FLAlertLayer::create("Restaurado", "Level restaurado! Reabra a aba My Levels para ver.", "OK")->show();
                refreshList();
                break;
            }
        }
    }

    void onDeletePermanent(CCObject* sender) {
        auto id = static_cast<CCNode*>(sender)->getID();
        geode::createQuickPopup(
            "Apagar Level",
            "Tem certeza que deseja apagar este level <cr>permanentemente</c>?",
            "Cancelar", "Apagar",
            [this, id](auto, bool btn2) {
                if (btn2) {
                    TrashManager::removeFromTrash(id);
                    this->refreshList();
                }
            }
        );
    }

    void onClearAll(CCObject*) {
        geode::createQuickPopup(
            "Esvaziar Lixeira",
            "Tem certeza que deseja apagar <cr>TODOS</c> os leveis da lixeira permanentemente?",
            "Cancelar", "Esvaziar",
            [this](auto, bool btn2) {
                if (btn2) {
                    TrashManager::clearAll();
                    this->refreshList();
                }
            }
        );
    }

public:
    static TrashPopup* create() {
        auto ret = new TrashPopup();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

class $modify(TrashEditLevelLayer, EditLevelLayer) {
    void confirmDelete(CCObject* sender) {
        if (this->m_level) {
            TrashManager::addLevelToTrash(this->m_level);
        }
        EditLevelLayer::confirmDelete(sender);
    }
};

class $modify(TrashLevelBrowserLayer, LevelBrowserLayer) {
    bool init(GJSearchObject* search) {
        if (!LevelBrowserLayer::init(search)) return false;

        if (search && search->m_searchType == SearchType::MyLevels) {
            auto trashSpr = CircleButtonSprite::createWithSpriteFrameName(
                "GJ_trashBtn_001.png",
                1.0f,
                CircleBaseColor::Green,
                CircleBaseSize::Medium
            );

            auto trashBtn = CCMenuItemSpriteExtra::create(
                trashSpr,
                this,
                menu_selector(TrashLevelBrowserLayer::onOpenTrash)
            );

            auto menu = CCMenu::create();
            menu->setID("trash-button-menu"_spr);
            menu->setPosition({85.f, 35.f});
            menu->addChild(trashBtn);
            this->addChild(menu);
        }

        return true;
    }

    void onOpenTrash(CCObject*) {
        TrashPopup::create()->show();
    }
};
