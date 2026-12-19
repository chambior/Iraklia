// Quotes (1.0.6): when a Priest or Philosopher is bought, a toast shows a quote and its source
// (text only, no voice). Priests: Homer and Hesiod; Philosophers: Greek philosophers; public domain
// translations, copied from Wikisource (client/assets/quotes.json, sources and links in the file).
// English (1.1.1): each quote has the same passage in an English public domain translation ("en" in
// the file); in English the toast shows it, without the voice (the recordings are French).
// Pure logic, tested by tests/quotes_tests.cpp.
#pragma once

#include "i18n.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace iraklia {

struct Quote {
    std::string text;
    std::string source;  // e.g. "Homère, Iliade, chant I, trad. Leconte de Lisle"
    std::string voice;   // file of the spoken quote (1.0.7), in sounds/citations; empty: text only (always in English)
    std::string url;     // page the text was copied from
};

// Quotes per pawn kind ("priest", "philosopher"), drawn without repetition: each one once before
// any comes back. A new game starts over (reset). `draw` gives the quote in the current language
// (i18n::lang()): the French one, or its "en" version (no voice; French text if a quote has none).
class QuoteDeck {
public:
    void load(const nlohmann::json& j) {
        book_.clear();
        en_.clear();
        for (const char* kind : {"priest", "philosopher", "virtue"}) {
            if (!j.contains(kind) || !j[kind].is_array()) continue;
            for (const auto& q : j[kind])
                if (q.is_object() && q.contains("text")) {
                    Quote fr{q.value("text", ""), q.value("source", ""), q.value("voice", ""), q.value("url", "")};
                    Quote en = fr;
                    en.voice.clear();
                    if (const auto e = q.find("en"); e != q.end() && e->is_object() && e->contains("text"))
                        en = {e->value("text", ""), e->value("source", ""), "", e->value("url", "")};
                    book_[kind].push_back(std::move(fr));
                    en_[kind].push_back(std::move(en));
                }
        }
        reset();
    }
    void reset() { drawn_.clear(); }
    bool empty(const std::string& kind) const { return !book_.contains(kind) || book_.at(kind).empty(); }
    std::size_t size(const std::string& kind) const { return empty(kind) ? 0 : book_.at(kind).size(); }

    template <class Rng>
    const Quote* draw(const std::string& kind, Rng& rng) {
        if (empty(kind)) return nullptr;
        const auto& all = book_.at(kind);
        auto& used = drawn_[kind];
        if (used.size() >= all.size()) used.clear();  // all used: start over
        std::vector<std::size_t> left;
        for (std::size_t i = 0; i < all.size(); ++i)
            if (std::ranges::find(used, i) == used.end()) left.push_back(i);
        // rng() % n rather than a standard library distribution, which differs from one platform to another:
        // the same draw everywhere (screenshots comparable between native and browser).
        const std::size_t pick = left[static_cast<std::size_t>(rng() % left.size())];
        used.push_back(pick);
        return i18n::lang() == i18n::Lang::en ? &en_.at(kind)[pick] : &all[pick];
    }

private:
    std::map<std::string, std::vector<Quote>> book_;  // French
    std::map<std::string, std::vector<Quote>> en_;    // English, same order
    std::map<std::string, std::vector<std::size_t>> drawn_;
};

// The quote in « » guillemets (English: “ ”) below `head`, then its source.
inline std::string quote_text(const std::string& head, const Quote& q) {
    // Excerpt of a longer sentence (starts with a lowercase letter): "…" in front, the text stays as is; without
    // final punctuation, "…" after it too. English excerpts may also stop before the end of a sentence that starts
    // with a capital (ending with a letter): "…" after them.
    const bool en = i18n::lang() == i18n::Lang::en;
    const bool cut_start = !q.text.empty() && q.text[0] >= 'a' && q.text[0] <= 'z';
    const char last = q.text.empty() ? '.' : q.text.back();
    const bool letter_end = (last >= 'a' && last <= 'z') || (last >= 'A' && last <= 'Z');
    const bool cut_end = (cut_start && last != '.' && last != '!' && last != '?') || (en && letter_end);
    std::string out = head + (en ? "\n“" : "\n« ") + (cut_start ? "… " : "") + q.text + (cut_end ? " …" : "") + (en ? "”" : " »");
    if (!q.source.empty()) out += "\n— " + q.source;
    return out;
}

// Toast text: `Vous avez obtenu un prêtre.`, the quote in quotation marks, then its source.
inline std::string quote_toast(const std::string& kind, int count, const Quote& q) {
    const bool priest = kind == "priest";
    if (i18n::lang() == i18n::Lang::en)
        return quote_text(count > 1 ? "You got " + std::to_string(count) + (priest ? " Priests." : " Philosophers.")
                                    : std::string(priest ? "You got a Priest." : "You got a Philosopher."),
                          q);
    return quote_text(count > 1 ? "Vous avez obtenu " + std::to_string(count) + (priest ? " prêtres." : " philosophes.")
                                : std::string(priest ? "Vous avez obtenu un prêtre." : "Vous avez obtenu un philosophe."),
                      q);
}

// Konami code (1.0.7): up up down down left right left right B A, fed key by key
// ('U', 'D', 'L', 'R', 'B', 'A'; any other key: 0). True on the last key of the sequence; the client
// then shows a "virtue" quote (cheating and virtue).
class KonamiCode {
public:
    bool feed(char k) {
        static constexpr std::string_view kSeq = "UUDDLRLRBA";
        if (k == kSeq[pos_]) ++pos_;
        else pos_ = k == 'U' ? (pos_ == 2 ? 2 : 1) : 0;  // "up up up": the last two still count
        if (pos_ < kSeq.size()) return false;
        pos_ = 0;
        return true;
    }

private:
    std::size_t pos_ = 0;
};

}  // namespace iraklia
