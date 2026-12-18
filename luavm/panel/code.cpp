#include "code.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace cheat::luavm::panel {
namespace {
const std::size_t npos = std::string::npos;

const char* const k_keywords[] = { "and", "break", "do", "else", "elseif", "end", "for", "goto", "if", "in", "not", "or", "repeat", "return", "then", "until", "while" };
const char* const k_storage[] = { "local", "function", "true", "false", "nil" };
const char* const k_builtins[] = {
    "print", "warn", "wait", "game", "workspace", "Instance", "Vector3", "getgc", "setgc", "pairs", "ipairs", "next", "type", "tostring",
    "tonumber", "select", "error", "assert", "pcall", "xpcall", "rawget", "rawset", "rawequal", "rawlen", "setmetatable",
    "getmetatable", "math", "string", "table", "coroutine", "utf8",
};

template <std::size_t N>
bool has(const char* const (&list)[N], const std::string& word) {
    for (const char* s : list)
        if (word == s) return true;
    return false;
}

bool word_char(char c) { return std::isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80; }

bool ident_start(char c) { return std::isalpha((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80; }

bool ends_word(const std::string& s, const char* w) {
    const std::size_t n = std::strlen(w);
    if (s.size() < n || s.compare(s.size() - n, n, w) != 0) return false;
    return s.size() == n || !word_char(s[s.size() - n - 1]);
}

bool opens_block(const std::string& head) {
    if (head.empty()) return false;
    if (ends_word(head, "then") || ends_word(head, "do") || ends_word(head, "else") || ends_word(head, "repeat")) return true;
    if (head.back() == '{') return true;
    return head.back() == ')' && head.find("function") != npos;
}

void lex_line(const std::string& t, std::size_t b, std::size_t e, Lex& st, std::vector<Token>* out) {
    auto emit = [&](std::size_t from, std::size_t to, Colour c) {
        if (out && to > from) out->push_back({ from, to, c });
    };
    auto close_long = [&](std::size_t from, int level) -> std::size_t {
        for (std::size_t j = from; j < e; ++j) {
            if (t[j] != ']') continue;
            std::size_t k = j + 1;
            int n = 0;
            while (k < e && t[k] == '=') { ++k; ++n; }
            if (k < e && t[k] == ']' && n == level) return k + 1;
        }
        return npos;
    };
    auto open_long = [&](std::size_t at, int& level) -> std::size_t {
        std::size_t k = at + 1;
        int n = 0;
        while (k < e && t[k] == '=') { ++k; ++n; }
        if (k < e && t[k] == '[') {
            level = n;
            return k + 1;
        }
        return npos;
    };
    std::size_t i = b;
    if (st.kind != 0) {
        const std::size_t end = close_long(i, st.level);
        const Colour col = st.kind == 1 ? c_comment : c_string;
        if (end == npos) {
            emit(i, e, col);
            return;
        }
        emit(i, end, col);
        i = end;
        st.kind = 0;
    }
    while (i < e) {
        const char c = t[i];
        if (c == ' ' || c == '\t') {
            std::size_t j = i;
            while (j < e && (t[j] == ' ' || t[j] == '\t')) ++j;
            emit(i, j, c_text);
            i = j;
            continue;
        }
        if (c == '-' && i + 1 < e && t[i + 1] == '-') {
            int level = 0;
            const std::size_t body = (i + 2 < e && t[i + 2] == '[') ? open_long(i + 2, level) : npos;
            if (body == npos) {
                emit(i, e, c_comment);
                return;
            }
            const std::size_t end = close_long(body, level);
            if (end == npos) {
                emit(i, e, c_comment);
                st.kind = 1;
                st.level = level;
                return;
            }
            emit(i, end, c_comment);
            i = end;
            continue;
        }
        if (c == '"' || c == '\'') {
            std::size_t j = i + 1;
            while (j < e && t[j] != c) {
                if (t[j] == '\\' && j + 1 < e) ++j;
                ++j;
            }
            if (j < e) ++j;
            emit(i, j, c_string);
            i = j;
            continue;
        }
        if (c == '[') {
            int level = 0;
            const std::size_t body = open_long(i, level);
            if (body != npos) {
                const std::size_t end = close_long(body, level);
                if (end == npos) {
                    emit(i, e, c_string);
                    st.kind = 2;
                    st.level = level;
                    return;
                }
                emit(i, end, c_string);
                i = end;
                continue;
            }
        }
        if (std::isdigit((unsigned char)c) || (c == '.' && i + 1 < e && std::isdigit((unsigned char)t[i + 1]))) {
            std::size_t j = i + 1;
            while (j < e && (std::isalnum((unsigned char)t[j]) || t[j] == '.' || ((t[j] == '+' || t[j] == '-') && (t[j - 1] == 'e' || t[j - 1] == 'E')))) ++j;
            emit(i, j, c_number);
            i = j;
            continue;
        }
        if (ident_start(c)) {
            std::size_t j = i + 1;
            while (j < e && word_char(t[j])) ++j;
            const std::string word = t.substr(i, j - i);
            std::size_t p = i;
            while (p > b && (t[p - 1] == ' ' || t[p - 1] == '\t')) --p;
            const bool member = p > b && (t[p - 1] == ':' || (t[p - 1] == '.' && !(p - 1 > b && t[p - 2] == '.')));
            std::size_t q = j;
            while (q < e && (t[q] == ' ' || t[q] == '\t')) ++q;
            const bool call = q < e && (t[q] == '(' || t[q] == '"' || t[q] == '\'' || t[q] == '{');
            Colour col = c_text;
            if (has(k_keywords, word)) col = c_keyword;
            else if (has(k_storage, word)) col = c_storage;
            else if (!member && has(k_builtins, word)) col = c_builtin;
            else if (call) col = c_call;
            else if (member) col = c_member;
            emit(i, j, col);
            i = j;
            continue;
        }
        emit(i, i + 1, c_punct);
        ++i;
    }
}
} // namespace

void Code::ensure() {
    if (!dirty_) return;
    starts_.assign(1, 0);
    for (std::size_t i = 0; i < text_.size(); ++i)
        if (text_[i] == '\n') starts_.push_back(i + 1);
    states_.assign(starts_.size(), Lex{});
    Lex st;
    max_cells_ = 0;
    for (std::size_t l = 0; l < starts_.size(); ++l) {
        states_[l] = st;
        const std::size_t b = starts_[l];
        const std::size_t e = end_of(l);
        lex_line(text_, b, e, st, nullptr);
        max_cells_ = std::max(max_cells_, cells(b, e));
    }
    dirty_ = false;
}

std::size_t Code::end_of(std::size_t line) const { return line + 1 < starts_.size() ? starts_[line + 1] - 1 : text_.size(); }

std::size_t Code::lines() {
    ensure();
    return starts_.size();
}

std::size_t Code::line_start(std::size_t line) {
    ensure();
    return starts_[std::min(line, starts_.size() - 1)];
}

std::size_t Code::line_end(std::size_t line) {
    ensure();
    return end_of(std::min(line, starts_.size() - 1));
}

std::size_t Code::line_of(std::size_t offset) {
    ensure();
    return (std::size_t)(std::upper_bound(starts_.begin(), starts_.end(), offset) - starts_.begin()) - 1;
}

std::size_t Code::cells(std::size_t b, std::size_t e) const {
    std::size_t n = 0;
    for (std::size_t i = b; i < e && i < text_.size(); ++i)
        if (((unsigned char)text_[i] & 0xC0) != 0x80) ++n;
    return n;
}

std::size_t Code::offset_at(std::size_t line, std::size_t cell) {
    ensure();
    line = std::min(line, starts_.size() - 1);
    std::size_t i = starts_[line];
    const std::size_t e = end_of(line);
    while (cell > 0 && i < e) {
        i = std::min(next_char(i), e);
        --cell;
    }
    return i;
}

std::size_t Code::max_cells() {
    ensure();
    return max_cells_;
}

void Code::tokens(std::size_t line, std::vector<Token>& out) {
    ensure();
    out.clear();
    line = std::min(line, starts_.size() - 1);
    Lex st = states_[line];
    lex_line(text_, starts_[line], end_of(line), st, &out);
}

std::string Code::clean(const char* s) {
    std::string out;
    for (; s && *s; ++s) {
        const unsigned char c = (unsigned char)*s;
        if (c == '\r') continue;
        if (c == 0xC2 && (unsigned char)s[1] == 0xA0) {
            out.push_back(' ');
            ++s;
            continue;
        }
        if (c == '\t') out.append(4, ' ');
        else if (c >= 32 || c == '\n') out.push_back((char)c);
    }
    return out;
}

void Code::set_text(const std::string& s) {
    text_ = clean(s.c_str());
    cursor_ = anchor_ = 0;
    undo_.clear();
    redo_.clear();
    dirty_ = true;
    want_valid_ = false;
    dedented_ = npos;
    last_kind_ = 0;
}

void Code::select_all() {
    anchor_ = 0;
    cursor_ = text_.size();
    want_valid_ = false;
}

void Code::set_cursor(std::size_t pos, bool extend) {
    cursor_ = std::min(pos, text_.size());
    if (!extend) anchor_ = cursor_;
    want_valid_ = false;
}

void Code::select_word(std::size_t pos) {
    pos = std::min(pos, text_.size());
    std::size_t b = pos;
    std::size_t e = pos;
    while (b > 0 && word_char(text_[b - 1])) --b;
    while (e < text_.size() && word_char(text_[e])) ++e;
    anchor_ = b;
    cursor_ = e;
    want_valid_ = false;
}

std::size_t Code::next_char(std::size_t i) const {
    if (i >= text_.size()) return text_.size();
    ++i;
    while (i < text_.size() && ((unsigned char)text_[i] & 0xC0) == 0x80) ++i;
    return i;
}

std::size_t Code::prev_char(std::size_t i) const {
    if (i == 0) return 0;
    --i;
    while (i > 0 && ((unsigned char)text_[i] & 0xC0) == 0x80) --i;
    return i;
}

std::size_t Code::word_left(std::size_t i) const {
    while (i > 0 && std::isspace((unsigned char)text_[i - 1])) --i;
    if (i > 0 && word_char(text_[i - 1])) {
        while (i > 0 && word_char(text_[i - 1])) --i;
    } else if (i > 0) {
        i = prev_char(i);
    }
    return i;
}

std::size_t Code::word_right(std::size_t i) const {
    const std::size_t n = text_.size();
    while (i < n && std::isspace((unsigned char)text_[i])) ++i;
    if (i < n && word_char(text_[i])) {
        while (i < n && word_char(text_[i])) ++i;
    } else if (i < n) {
        i = next_char(i);
    }
    return i;
}

void Code::move_left(bool word, bool extend) {
    if (!extend && !word && has_selection()) {
        set_cursor(sel_begin(), false);
        return;
    }
    set_cursor(word ? word_left(cursor_) : prev_char(cursor_), extend);
}

void Code::move_right(bool word, bool extend) {
    if (!extend && !word && has_selection()) {
        set_cursor(sel_end(), false);
        return;
    }
    set_cursor(word ? word_right(cursor_) : next_char(cursor_), extend);
}

void Code::move_vertical(long delta, bool extend) {
    ensure();
    const std::size_t line = line_of(cursor_);
    if (!want_valid_) {
        want_ = cells(starts_[line], cursor_);
        want_valid_ = true;
    }
    const long target = std::clamp((long)line + delta, 0L, (long)starts_.size() - 1);
    std::size_t pos = 0;
    if (target == (long)line) pos = delta < 0 ? 0 : text_.size();
    else pos = offset_at((std::size_t)target, want_);
    const std::size_t keep = want_;
    set_cursor(pos, extend);
    want_ = keep;
    want_valid_ = true;
}

void Code::home(bool extend) {
    ensure();
    const std::size_t l = line_of(cursor_);
    const std::size_t ls = starts_[l];
    const std::size_t le = end_of(l);
    std::size_t first = ls;
    while (first < le && text_[first] == ' ') ++first;
    set_cursor(cursor_ == first ? ls : first, extend);
}

void Code::end(bool extend) {
    ensure();
    set_cursor(end_of(line_of(cursor_)), extend);
}

void Code::doc_start(bool extend) { set_cursor(0, extend); }

void Code::doc_end(bool extend) { set_cursor(text_.size(), extend); }

void Code::snapshot(int kind, double now) {
    const bool merge = kind == last_kind_ && (kind == 1 || kind == 4 || kind == 5) && now - last_time_ < 1.0 && !undo_.empty();
    if (!merge) {
        undo_.push_back({ text_, cursor_, anchor_ });
        if (undo_.size() > 128) undo_.erase(undo_.begin());
    }
    redo_.clear();
    last_kind_ = kind;
    last_time_ = now;
}

void Code::replace(std::size_t b, std::size_t e, const std::string& s) {
    text_.replace(b, e - b, s);
    cursor_ = anchor_ = b + s.size();
    dirty_ = true;
    want_valid_ = false;
}

void Code::dedent() {
    ensure();
    const std::size_t l = line_of(cursor_);
    const std::size_t ls = starts_[l];
    const std::size_t le = end_of(l);
    if (cursor_ != le || dedented_ == l) return;
    std::size_t i = ls;
    while (i < le && text_[i] == ' ') ++i;
    if (i - ls < 4) return;
    const std::string word = text_.substr(i, le - i);
    if (word != "end" && word != "else" && word != "elseif" && word != "until" && word != "}") return;
    text_.erase(ls, 4);
    cursor_ -= 4;
    anchor_ = cursor_;
    dirty_ = true;
    dedented_ = l;
}

void Code::insert(const std::string& s, int kind, double now) {
    if (s.empty()) return;
    snapshot(kind, now);
    replace(sel_begin(), sel_end(), s);
    if (kind == 1) dedent();
}

void Code::backspace(bool word, double now) {
    if (has_selection()) {
        snapshot(4, now);
        replace(sel_begin(), sel_end(), "");
        return;
    }
    if (cursor_ == 0) return;
    snapshot(4, now);
    replace(word ? word_left(cursor_) : prev_char(cursor_), cursor_, "");
}

void Code::erase(bool word, double now) {
    if (has_selection()) {
        snapshot(5, now);
        replace(sel_begin(), sel_end(), "");
        return;
    }
    if (cursor_ >= text_.size()) return;
    snapshot(5, now);
    replace(cursor_, word ? word_right(cursor_) : next_char(cursor_), "");
}

void Code::newline(double now) {
    ensure();
    snapshot(2, now);
    const std::size_t b = sel_begin();
    const std::size_t e = sel_end();
    const std::size_t ls = starts_[line_of(b)];
    std::size_t indent = 0;
    while (ls + indent < b && text_[ls + indent] == ' ') ++indent;
    std::string head = text_.substr(ls, b - ls);
    while (!head.empty() && (head.back() == ' ' || head.back() == '\t')) head.pop_back();
    std::string add = "\n" + std::string(indent, ' ');
    if (opens_block(head)) add.append(4, ' ');
    replace(b, e, add);
    dedented_ = npos;
}

void Code::tab(bool back, double now) {
    ensure();
    const std::size_t b = sel_begin();
    const std::size_t e = sel_end();
    const std::size_t l0 = line_of(b);
    std::size_t l1 = line_of(e);
    const bool multi = has_selection() && l1 > l0;
    if (!multi && !back) {
        snapshot(3, now);
        replace(b, e, std::string(4 - cells(starts_[l0], b) % 4, ' '));
        return;
    }
    if (!multi) {
        const std::size_t ls = starts_[l0];
        std::size_t n = 0;
        while (n < 4 && ls + n < text_.size() && text_[ls + n] == ' ') ++n;
        if (n == 0) return;
        snapshot(3, now);
        text_.erase(ls, n);
        cursor_ = cursor_ >= ls + n ? cursor_ - n : ls;
        anchor_ = anchor_ >= ls + n ? anchor_ - n : ls;
        dirty_ = true;
        want_valid_ = false;
        return;
    }
    if (e == starts_[l1]) --l1;
    snapshot(3, now);
    for (std::size_t l = l1 + 1; l-- > l0;) {
        const std::size_t ls = starts_[l];
        if (!back) {
            text_.insert(ls, 4, ' ');
            continue;
        }
        std::size_t n = 0;
        while (n < 4 && ls + n < text_.size() && text_[ls + n] == ' ') ++n;
        text_.erase(ls, n);
    }
    dirty_ = true;
    ensure();
    anchor_ = starts_[l0];
    cursor_ = end_of(l1);
    want_valid_ = false;
}

std::string Code::current_line() {
    ensure();
    const std::size_t l = line_of(cursor_);
    return text_.substr(starts_[l], end_of(l) - starts_[l]) + "\n";
}

void Code::cut_line(double now) {
    ensure();
    const std::size_t l = line_of(cursor_);
    const std::size_t le = end_of(l);
    std::size_t b = starts_[l];
    const std::size_t e = le < text_.size() ? le + 1 : le;
    if (e == le && b > 0) --b;
    snapshot(6, now);
    replace(b, e, "");
}

void Code::undo() {
    if (undo_.empty()) return;
    redo_.push_back({ text_, cursor_, anchor_ });
    Snap s = std::move(undo_.back());
    undo_.pop_back();
    text_ = std::move(s.text);
    cursor_ = s.cursor;
    anchor_ = s.anchor;
    dirty_ = true;
    want_valid_ = false;
    last_kind_ = 0;
    dedented_ = npos;
}

void Code::redo() {
    if (redo_.empty()) return;
    undo_.push_back({ text_, cursor_, anchor_ });
    Snap s = std::move(redo_.back());
    redo_.pop_back();
    text_ = std::move(s.text);
    cursor_ = s.cursor;
    anchor_ = s.anchor;
    dirty_ = true;
    want_valid_ = false;
    last_kind_ = 0;
    dedented_ = npos;
}
} // namespace cheat::luavm::panel
