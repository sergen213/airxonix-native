#pragma once
// The pieces of music of the user's copy, music/00.mus to music/99.mus: plain samples, read when a piece begins.
#include <filesystem>
#include "engine/sound.h"

namespace airxonix::data {
class MusicFiles final : public engine::MusicSource {
public:
    explicit MusicFiles(std::filesystem::path game_dir) : game_dir_(std::move(game_dir)) {}
    engine::Samples load(int track) override;       // 0x40ac70 OpenMusic
private:
    std::filesystem::path game_dir_;
    int last_track_ = -1;                           // the same piece often begins again
    engine::Samples last_;
};
} // namespace airxonix::data
