//
// Created by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <filesystem>
#include <initializer_list>
#include <istream>
#include <map>
#include <string>
#include <string_view>
#include "TextKey.hpp"

namespace merutilm::biome {

    /** The texts of the chosen language. Loaded once before the first text is shown; reading is safe on every thread after that. */
    class Localization {
    public:
        /** What takes the place of { $name } in a text. */
        struct Argument {
            std::string_view name;
            std::string value;
        };

        Localization() = delete;

        /**
         * Reads one .ftl file over the texts that are there: first a complete language, then one that may still have gaps.
         * Throws when the file cannot be read, holds an unknown id or when a text is still missing afterwards.
         */
        static void load(const std::filesystem::path &file);

        /** The text as it stands in the file. The pointer stays valid until the next load. */
        [[nodiscard]] static const char *get(TextKey key);

        /** The text with its places filled in; a place without an argument stays visible. */
        [[nodiscard]] static std::string format(TextKey key, std::initializer_list<Argument> arguments);

        /** The id in the files: TAB_TIME is tab-time. */
        [[nodiscard]] static std::string idOf(TextKey key);

        /** The part of the Fluent syntax that is used here: comments, "id = text" and indented lines that go on with the text. */
        [[nodiscard]] static std::map<std::string, std::string> parse(std::istream &input);
    };
} // namespace merutilm::biome
