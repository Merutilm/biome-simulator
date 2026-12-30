//
// Created by Claude Opus 5.6 on 2026-12-30.
//

#include "Localization.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <stdexcept>

namespace merutilm::biome {

    namespace {
        constexpr auto COUNT = static_cast<uint32_t>(TextKey::COUNT);

#define BIOME_SIM_TEXT_KEY(name) #name,
        constexpr std::array<std::string_view, COUNT> KEY_NAMES = {BIOME_SIM_TEXT_KEYS(BIOME_SIM_TEXT_KEY)};
#undef BIOME_SIM_TEXT_KEY

        std::array<std::string, COUNT> &texts() {
            static std::array<std::string, COUNT> all;
            return all;
        }

        std::string_view trimmed(const std::string_view text) {
            constexpr std::string_view BLANK = " \t\r";
            const size_t first = text.find_first_not_of(BLANK);
            return first == std::string_view::npos ? std::string_view{} : text.substr(first, text.find_last_not_of(BLANK) - first + 1);
        }
    } // namespace

    void Localization::load(const std::filesystem::path &file) {
        std::ifstream input(file);
        if (!input) throw std::runtime_error("Texts not found: " + file.string());
        std::map<std::string, std::string> entries = parse(input);
        std::array<std::string, COUNT> next = texts();
        for (uint32_t i = 0; i < COUNT; ++i) {
            const std::string id = idOf(static_cast<TextKey>(i));
            if (auto entry = entries.extract(id); !entry.empty()) next[i] = std::move(entry.mapped());
            if (next[i].empty()) throw std::runtime_error("Text without words in " + file.string() + ": " + id);
        }
        if (!entries.empty()) throw std::runtime_error("Unknown text in " + file.string() + ": " + entries.begin()->first);
        texts() = std::move(next);
    }

    const char *Localization::get(const TextKey key) { return texts()[static_cast<uint32_t>(key)].c_str(); }

    std::string Localization::format(const TextKey key, const std::initializer_list<Argument> arguments) {
        const std::string_view text = texts()[static_cast<uint32_t>(key)];
        std::string filled;
        size_t done = 0;
        for (size_t open = text.find('{'); open != std::string_view::npos; open = text.find('{', done)) {
            const size_t close = text.find('}', open);
            const size_t end = close == std::string_view::npos ? text.size() : close + 1;
            const std::string_view place = trimmed(text.substr(open + 1, end - open - 2));
            const auto argument = std::ranges::find_if(arguments, [place](const Argument &a) { return place.starts_with('$') && place.substr(1) == a.name; });
            filled += text.substr(done, open - done);
            filled += argument != arguments.end() ? std::string_view(argument->value) : text.substr(open, end - open);
            done = end;
        }
        filled += text.substr(done);
        return filled;
    }

    std::string Localization::idOf(const TextKey key) {
        std::string id(KEY_NAMES[static_cast<uint32_t>(key)]);
        std::ranges::transform(id, id.begin(), [](const char c) { return c == '_' ? '-' : static_cast<char>(std::tolower(static_cast<uint8_t>(c))); });
        return id;
    }

    std::map<std::string, std::string> Localization::parse(std::istream &input) {
        std::map<std::string, std::string> entries;
        std::string *last = nullptr;
        for (std::string line; std::getline(input, line);) {
            const std::string_view words = trimmed(line);
            const size_t equals = line.find('=');
            if (words.empty() || line.front() == '#') {
                last = nullptr;
            } else if (line.front() == ' ') {
                if (last == nullptr) throw std::runtime_error("Text without an id: " + line);
                if (!last->empty()) *last += '\n';
                *last += words;
            } else {
                if (equals == std::string::npos) throw std::runtime_error("Neither a text nor a comment: " + line);
                const auto [entry, added] = entries.emplace(trimmed(std::string_view(line).substr(0, equals)), trimmed(std::string_view(line).substr(equals + 1)));
                if (!added) throw std::runtime_error("Text given twice: " + entry->first);
                last = &entry->second;
            }
        }
        return entries;
    }
} // namespace merutilm::biome
