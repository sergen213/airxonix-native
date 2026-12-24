// Runs the two programs that compare the native game with the original, for every edition the user has.
#include <algorithm>
#include <array>
#include <cstdio>
#include <gtest/gtest.h>
#include <map>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include "original/builds_under_test.h"

namespace {
struct Result {
    int exit_status = -1;
    std::string text;
    struct Function { uint64_t calls = 0, different = 0; };
    std::map<std::string, Function> functions;          // the table at the end of airxonix-shadow
    std::string line(const std::string& first_word) const {
        std::istringstream in(text);
        for (std::string l; std::getline(in, l);) if (l.starts_with(first_word)) return l;
        return {};
    }
};
Result run(const std::string& program, const std::filesystem::path& game, const std::string& arguments) {
    Result r;
    const std::string command = "'" + program + "' '" + game.string() + "' " + arguments + " 2>&1";
    std::FILE* pipe = ::popen(command.c_str(), "r");
    if (!pipe) return r;
    std::array<char, 4096> block;
    while (const size_t n = std::fread(block.data(), 1, block.size(), pipe)) r.text.append(block.data(), n);
    const int status = ::pclose(pipe);
    r.exit_status = WIFEXITED(status) ? WEXITSTATUS(status) : 128;
    std::istringstream in(r.text);
    bool table = false;
    for (std::string l; std::getline(in, l);) {
        if (l.starts_with("function ")) { table = true; continue; }
        std::istringstream words(l);
        std::string name;
        Result::Function f;
        if (table && words >> name >> f.calls >> f.different) r.functions[name] = f;
    }
    return r;
}

class Reference : public testing::TestWithParam<const char*> {
protected:
    void SetUp() override {
        const auto* dir = airxonix::test::game_of(GetParam());
        if (!dir) GTEST_SKIP() << "no copy of the build " << GetParam() << " (AIRXONIX_GAME_DIR, AIRXONIX_GAMES_DIR)";
        game_ = *dir;
    }
    Result shadow(const std::string& arguments) { return run(SHADOW_PROGRAM, game_, arguments); }
    std::filesystem::path game_;
};
} // namespace

TEST_P(Reference, RightFunctionsAreFoundEqual) {
    const Result r = shadow("--self-check --only harness --steps 3000");
    EXPECT_EQ(r.exit_status, 0) << r.text;
    ASSERT_EQ(r.functions.size(), 4u) << r.text;
    for (const auto& [name, f] : r.functions) { EXPECT_GT(f.calls, 100u) << name; EXPECT_EQ(f.different, 0u) << name; }
    EXPECT_EQ(r.line("no address"), "");
}
TEST_P(Reference, WrongFunctionsAreCaught) {
    const Result r = shadow("--self-check --only harness-wrong --steps 3000");
    EXPECT_EQ(r.exit_status, 1) << r.text;
    ASSERT_EQ(r.functions.size(), 5u) << r.text;
    for (const auto& [name, f] : r.functions) { EXPECT_GT(f.calls, 100u) << name; EXPECT_EQ(f.different, f.calls) << name; }
    for (const char* what : {"returned value", "world.step_ms", "random", "single sound", "picture: "}) EXPECT_NE(r.text.find(what), std::string::npos) << what;
}
// Watching must not change what is watched.
TEST_P(Reference, TheOriginalPlaysTheSameGameUnderObservation) {
    const Result alone = shadow("--self-check --plain --steps 4000"), watched = shadow("--self-check --only harness --steps 4000");
    ASSERT_NE(alone.line("state"), "") << alone.text;
    EXPECT_EQ(alone.line("state"), watched.line("state"));
}

// The acceptance of the native game: all functions alone, and the whole game through all menus and the first levels.
TEST_P(Reference, EveryNativeFunctionDoesWhatTheOriginalDoes) {
    const Result r = shadow("--menus --steps 6000");
    EXPECT_EQ(r.exit_status, 0) << r.text;
    EXPECT_GT(r.functions.size(), 100u);
}
TEST_P(Reference, TheNativeGameIsEqualPictureByPicture) {
    const Result r = run(LOCKSTEP_PROGRAM, game_, "--menus --steps 9000");
    EXPECT_EQ(r.exit_status, 0) << r.text;
    EXPECT_TRUE(r.line("compared 9000 pictures").ends_with(" 0 differ")) << r.text;
}

INSTANTIATE_TEST_SUITE_P(Builds, Reference, testing::Values("milka-en", "greenstreet-en", "milka-bs", "milka-hr", "milka-sr", "milka-sl"),
                         [](const auto& i) { std::string n = i.param; std::ranges::replace(n, '-', '_'); return n; });
