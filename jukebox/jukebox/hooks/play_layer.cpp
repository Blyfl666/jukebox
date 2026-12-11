#include <Geode/modify/PlayLayer.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/MusicDownloadManager.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/loader/Mod.hpp>
#include <Geode/loader/Log.hpp>
#include <asp/fs/fs.hpp>
#include <asp/fs/std.hpp>  // IWYU pragma: keep

#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "jukebox/managers/nong_manager.hpp"
#include "jukebox/nong/nong.hpp"

using namespace geode::prelude;
using namespace jukebox;

class $modify(JBPlayLayer, PlayLayer) {
    struct Fields {
        int64_t m_shuffleAttemptCounter = 0;
        bool m_hasEnteredFirstAttempt = false;
        bool m_needsMusicReload = false;
    };

    void onEnter() {
        PlayLayer::onEnter();
        m_fields->m_shuffleAttemptCounter = 0;
        m_fields->m_hasEnteredFirstAttempt = false;
        m_fields->m_needsMusicReload = false;
    }

    void resetLevel() {
        int64_t shuffleX = Mod::get()->getSettingValue<int64_t>("shuffle-every-x-attempts");

        if (!m_fields->m_hasEnteredFirstAttempt) {
            m_fields->m_hasEnteredFirstAttempt = true;
        } else if (shuffleX > 0) {
            m_fields->m_shuffleAttemptCounter++;
            if (m_fields->m_shuffleAttemptCounter >= shuffleX) {
                m_fields->m_shuffleAttemptCounter = 0;
                this->shuffleToRandomNong();
            }
        } else {
            Notification::create(fmt::format("JB Debug: setting shuffleX = {}", shuffleX), NotificationIcon::Warning, 2.0f)->show();
        }

        PlayLayer::resetLevel();

        if (m_fields->m_needsMusicReload) {
            m_fields->m_needsMusicReload = false;
            this->startMusic();
        }
    }

    void shuffleToRandomNong() {
        auto* level = this->m_level;
        if (!level) { return; }

        int rawID = level->m_songID;
        int songID = rawID;
        if (songID == 0) {
            songID = (-level->m_audioTrack) - 1;
        }
        songID = NongManager::get().adjustSongID(songID, rawID == 0);

        auto nongsOpt = NongManager::get().getNongs(songID);
        if (!nongsOpt.has_value()) {
            Notification::create(
                fmt::format("JB Debug: No nongs for ID {} (raw {})", songID, rawID),
                NotificationIcon::Warning,
                2.5f
            )->show();
            return;
        }

        Nongs* nongs = nongsOpt.value();
        std::string activeID = nongs->active()->metadata()->uniqueID;

        std::vector<Song*> candidates;
        auto addIfValid = [&](Song* song) {
            if (!song) { return; }
            if (song->metadata()->uniqueID == activeID) { return; }
            const auto path = song->path();
            if (!path.has_value() || !asp::fs::exists(path.value())) { return; }
            candidates.push_back(song);
        };

        for (auto& local : nongs->locals()) { addIfValid(local.get()); }
        for (auto& ytSong : nongs->youtube()) { addIfValid(ytSong.get()); }

        if (candidates.empty()) {
            Notification::create(
                fmt::format("JB Debug: ID {} has 0 other songs (L:{} Y:{})", songID, nongs->locals().size(), nongs->youtube().size()),
                NotificationIcon::Warning,
                2.5f
            )->show();
            return;
        }

        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> dis(0, static_cast<int>(candidates.size()) - 1);
        Song* chosen = candidates[dis(gen)];

        if (auto err = NongManager::get().setActiveSong(songID, chosen->metadata()->uniqueID); err.isErr()) {
            Notification::create(fmt::format("JB Error: {}", err.unwrapErr()), NotificationIcon::Error, 2.5f)->show();
            return;
        }

        m_fields->m_needsMusicReload = true;

        if (auto* engine = FMODAudioEngine::sharedEngine()) {
            engine->stopAllMusic(true);
        }

        Notification::create(
            fmt::format("Shuffled to: {}", chosen->metadata()->name),
            NotificationIcon::Info,
            1.5f
        )->show();
    }
};

