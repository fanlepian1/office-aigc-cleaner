#pragma once
#include <filesystem>
#include <string>

namespace clean {
namespace fs = std::filesystem;
enum class State { waiting, ready, absent, saved, failed };
struct Result {
    State state = State::waiting;
    std::wstring message;
    fs::path output;
    int count = 0;
};
Result process(const fs::path& source, bool save, const fs::path& folder = {});
}
