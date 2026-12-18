#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cheat::luavm::panel {
enum Colour : unsigned char { c_text, c_keyword, c_storage, c_number, c_string, c_comment, c_builtin, c_call, c_member, c_punct };

struct Token {
    std::size_t b;
    std::size_t e;
    Colour colour;
};

struct Lex {
    int kind = 0;
    int level = 0;
};

class Code {
public:
    const std::string& text() const { return text_; }
    std::size_t cursor() const { return cursor_; }
    bool has_selection() const { return cursor_ != anchor_; }
    std::size_t sel_begin() const { return cursor_ < anchor_ ? cursor_ : anchor_; }
    std::size_t sel_end() const { return cursor_ < anchor_ ? anchor_ : cursor_; }
    std::string selected() const { return text_.substr(sel_begin(), sel_end() - sel_begin()); }

    std::size_t lines();
    std::size_t line_start(std::size_t line);
    std::size_t line_end(std::size_t line);
    std::size_t line_of(std::size_t offset);
    std::size_t cells(std::size_t b, std::size_t e) const;
    std::size_t offset_at(std::size_t line, std::size_t cell);
    std::size_t max_cells();
    void tokens(std::size_t line, std::vector<Token>& out);

    void set_text(const std::string& s);
    void select_all();
    void set_cursor(std::size_t pos, bool extend);
    void select_word(std::size_t pos);
    void move_left(bool word, bool extend);
    void move_right(bool word, bool extend);
    void move_vertical(long lines, bool extend);
    void home(bool extend);
    void end(bool extend);
    void doc_start(bool extend);
    void doc_end(bool extend);

    void insert(const std::string& s, int kind, double now);
    void backspace(bool word, double now);
    void erase(bool word, double now);
    void newline(double now);
    void tab(bool back, double now);
    void cut_line(double now);
    std::string current_line();
    void undo();
    void redo();

    static std::string clean(const char* s);

private:
    struct Snap {
        std::string text;
        std::size_t cursor;
        std::size_t anchor;
    };

    void ensure();
    void snapshot(int kind, double now);
    void replace(std::size_t b, std::size_t e, const std::string& s);
    void dedent();
    std::size_t next_char(std::size_t i) const;
    std::size_t prev_char(std::size_t i) const;
    std::size_t word_left(std::size_t i) const;
    std::size_t word_right(std::size_t i) const;
    std::size_t end_of(std::size_t line) const;

    std::string text_;
    std::size_t cursor_ = 0;
    std::size_t anchor_ = 0;
    std::vector<std::size_t> starts_{ 0 };
    std::vector<Lex> states_{ Lex{} };
    std::size_t max_cells_ = 0;
    bool dirty_ = true;
    std::size_t want_ = 0;
    bool want_valid_ = false;
    std::size_t dedented_ = std::string::npos;
    std::vector<Snap> undo_;
    std::vector<Snap> redo_;
    int last_kind_ = 0;
    double last_time_ = 0;
};
} // namespace cheat::luavm::panel
