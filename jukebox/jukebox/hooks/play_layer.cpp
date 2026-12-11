#include <Geode/modify/PlayLayer.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/loader/Mod.hpp>
#include <Geode/loader/Log.hpp>
#include <asp/fs/fs.hpp>
#include <asp/fs/std.hpp>  // IWYU pragma: keep

#include <random>
#include <string>
#include <vector>

#include "jukebox/managers/nong_manager.hpp"
#include "jukebox/nong/nong.hpp"

using namespace geode::prelude;
using namespace jukebox;

class $modify(JBPlayLayer, PlayLayer) {
    struct Fields {
        int m_shuffleAttemptCounter = 0;
    };

    // Fires once when the level scene is entered, before the first attempt.
    // Resetting here keeps the attempt count exact for this session,
    // regardless of whether the game calls resetLevel() during init.
    void onEnter() {
        PlayLayer::onEnter();
        m_fields->m_shuffleAttemptCounter = 0;
    }

    void resetLevel() {
        // Count this completed attempt, and shuffle *before* the original
        // reset runs so the game starts music from the newly active song.
        int shuffleX = Mod::get()->getSettingValue<int>("shuffle-every-x-attempts");
        if (shuffleX > 0 && ++m_fields->m_shuffleAttemptCounter >= shuffleX) {
            m_fields->m_shuffleAttemptCounter = 0;
            this->shuffleToRandomNong();
        }

        PlayLayer::resetLevel();
    }

    void shuffleToRandomNong() {
        auto* level = this->m_level;
        if (!level) { return; }

        // Same song ID derivation Jukebox already uses in its
        // GJGameLevel / LevelCell hooks: custom songs use m_songID,
        // RobTop songs are referenced by their audio track.
        int songID = level->m_songID;
        if (songID == 0) {
            songID = (-level->m_audioTrack) - 1;
        }
        // adjustSongID is a no-op for these values (custom IDs are
        // positive, RobTop-derived IDs are already negative), but we
        // call it anyway to match how the rest of Jukebox resolves IDs.
        songID = NongManager::get().adjustSongID(songID, level->m_songID == 0);

        auto nongsOpt = NongManager::get().getNongs(songID);
        if (!nongsOpt.has_value()) { return; }

        Nongs* nongs = nongsOpt.value();
        std::string activeID = nongs->active()->metadata()->uniqueID;

        // Collect saved local NONGs/mashups for this song ID, excluding
        // the one currently active and any whose audio file is missing.
        // (locals() does not include the original default song.)
        std::vector<LocalSong*> candidates;
        for (auto& local : nongs->locals()) {
            if (local->metadata()->uniqueID == activeID) { continue; }
            const auto path = local->path();
            if (!path.has_value() || !asp::fs::exists(path.value())) { continue; }
            candidates.push_back(local.get());
        }

        if (candidates.empty()) { return; }

        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> dis(0, static_cast<int>(candidates.size()) - 1);
        LocalSong* chosen = candidates[dis(gen)];

        if (auto err = NongManager::get().setActiveSong(songID, chosen->metadata()->uniqueID); err.isErr()) {
            log::error("Jukebox shuffle: failed to set active song: {}", err.unwrapErr());
        }
    }
};
