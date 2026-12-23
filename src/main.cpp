#include <Geode/Geode.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/modify/LocalLevelManager.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <chrono>
#include <filesystem>

using namespace geode::prelude;

// Estrutura simples para guardar os dados do level na lixeira
struct TrashedLevel {
    std::string id;
    std::string name;
    std::string levelString;
    int songID;
    int audioTrack;
    int version;
    int objects;
    std::string deletedAt;
};

template <>
struct matjson::Serialize<TrashedLevel> {
    static Result<TrashedLevel> fromJson(matjson::Value const& value) {
        return Ok(TrashedLevel{
            .id = value["id"].asString().unwrapOr(""),
            .name = value["name"].asString().unwrapOr("Unnamed"),
            .levelString = value["levelString"].asString().unwrapOr(""),
            .songID = static_cast<int>(value["songID"].asInt().unwrapOr(0)),
            .audioTrack = static_cast<int>(value["audioTrack"].asInt().unwrapOr(0)),
            .version = static_cast<int>(value["version"].asInt().unwrapOr(1)),
            .objects = static_cast<int>(value["objects"].asInt().unwrapOr(0)),
            .deletedAt = value["deletedAt"].asString().unwrapOr("")
        });
    }

    static matjson::Value toJson(TrashedLevel const& value) {
        return matjson::makeObject({
            {"id", value.id},
            {"name", value.name},
            {"levelString", value.levelString},
            {"songID", value.songID},
            {"audioTrack", value.audioTrack},
            {"version", value.version},
            {"objects", value.objects},
            {"deletedAt", value.deletedAt}
        });
    }
};

class TrashManager {
public:
    static std::filesystem::path getTrashFilePath() {
        return Mod::get()->getSaveDir() / "trash_levels.json";
    }

    static std::vector<TrashedLevel> loadTrash() {
        auto path = getTrashFilePath();
        if (!std::filesystem::exists(path)) {
            return {};
        }
        auto data = file::readJson(path);
        if (!data) return {};
        return data.unwrap().as<std::vector<TrashedLevel>>().unwrapOr(std::vector<TrashedLevel>{});
    }

    static void saveTrash(std::vector<TrashedLevel> const& levels) {
        auto path = getTrashFilePath();
        (void)file::writeString(path, matjson::Value(levels).dump());
    }

    static void addLevelToTrash(GJGameLevel* level) {
        if (!level) return;

        auto levels = loadTrash();
        auto now = std::chrono::system_clock::now();
        auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();

        TrashedLevel item;
        item.id = fmt::format("{}_{}", level->m_levelName, timestamp);
        item.name = level->m_levelName;
        item.levelString = level->m_levelString;
        item.songID = level->m_songID;
        item.audioTrack = level->m_audioTrack;
        item.version = level->m_levelVersion;
        item.objects = level->m_objectCount;
        item.deletedAt = fmt::format("{}", timestamp);

        levels.insert(levels.begin(), item);
        saveTrash(levels);
    }

    static void restoreLevel(TrashedLevel const& item) {
        auto newLevel = GameLevelManager::sharedState()->createNewLevel();
        newLevel->m_levelName = item.name;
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
};

// Pop-up da Lixeira
class TrashPopup : public Popup<> {
protected:
    ScrollLayer* m_scrollLayer = nullptr;
    CCLabelBMFont* m_emptyLabel = nullptr;

    bool setup() override {
        this->setTitle("Lixeira de Leveis");

        auto winSize = m_mainLayer->getContentSize();

        auto listBg = CCLayerColor::create({0, 0, 0, 90}, 340.f, 190.f);
        listBg->setPosition({(winSize.width - 340.f) / 2.f, 25.f});
        m_mainLayer->addChild(listBg);

        m_scrollLayer = ScrollLayer::create({340.f, 190.f});
        m_scrollLayer->setPosition(listBg->getPosition());
        m_mainLayer->addChild(m_scrollLayer);

        m_emptyLabel = CCLabelBMFont::create("A lixeira esta vazia.", "bigFont.fnt");
        m_emptyLabel->setScale(0.45f);
        m_emptyLabel->setPosition({winSize.width / 2.f, 120.f});
        m_mainLayer->addChild(m_emptyLabel);

        refreshList();
        return true;
    }

    void refreshList() {
        m_scrollLayer->m_contentLayer->removeAllChildren();
        auto levels = TrashManager::loadTrash();

        m_emptyLabel->setVisible(levels.empty());
        if (levels.empty()) return;

        float itemHeight = 42.f;
        float totalHeight = std::max(190.f, levels.size() * itemHeight);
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
            nameLabel->setPosition({10.f, itemHeight / 2.f});
            nameLabel->limitLabelWidth(170.f, 0.45f, 0.1f);
            cell->addChild(nameLabel);

            auto menu = CCMenu::create();
            menu->setPosition({0.f, 0.f});
            cell->addChild(menu);

            // Botão Restaurar
            auto restoreSpr = ButtonSprite::create("Restaurar", "goldFont.fnt", "GJ_button_01.png", 0.7f);
            restoreSpr->setScale(0.55f);
            auto restoreBtn = CCMenuItemSpriteExtra::create(
                restoreSpr, this, menu_selector(TrashPopup::onRestore)
            );
            restoreBtn->setPosition({245.f, itemHeight / 2.f});
            restoreBtn->setID(item.id);
            menu->addChild(restoreBtn);

            // Botão Apagar Permanente
            auto delSpr = CCSprite::createWithSpriteFrameName("GJ_deleteBtn_001.png");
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
        TrashManager::removeFromTrash(id);
        refreshList();
    }

public:
    static TrashPopup* create() {
        auto ret = new TrashPopup();
        if (ret && ret->initAnchored(380.f, 240.f)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

// Intercepta o delete no LocalLevelManager
class $modify(TrashLocalLevelManager, LocalLevelManager) {
    void deleteLevel(GJGameLevel* level) {
        TrashManager::addLevelToTrash(level);
        LocalLevelManager::deleteLevel(level);
    }
};

// Adiciona o botão verde da lixeira no canto inferior esquerdo da tela My Levels
class $modify(TrashLevelBrowserLayer, LevelBrowserLayer) {
    bool init(GJSearchObject* search) {
        if (!LevelBrowserLayer::init(search)) return false;

        if (search && search->m_searchType == SearchType::MyLevels) {
            auto trashSpr = CircleButtonSprite::createWithSpriteFrameName(
                "GJ_deleteBtn_001.png",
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
            menu->setPosition({110.f, 42.f});
            menu->addChild(trashBtn);
            this->addChild(menu);
        }

        return true;
    }

    void onOpenTrash(CCObject*) {
        TrashPopup::create()->show();
    }
};
