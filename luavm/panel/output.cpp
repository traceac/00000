#include "output.h"
#include "../../ui/imgui_ui.h"

#include "../../../gui/imgui/imgui.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace cheat::luavm::panel {
namespace {
std::size_t step(const std::string& s, std::size_t i) {
    ++i;
    while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80) ++i;
    return i;
}

std::size_t width(char c) { return c == '\t' ? 4 : 1; }

std::size_t cells(const std::string& s, std::size_t b, std::size_t e) {
    std::size_t n = 0;
    for (std::size_t i = b; i < e; i = step(s, i)) n += width(s[i]);
    return n;
}

std::size_t advance(const std::string& s, std::size_t b, std::size_t e, std::size_t want) {
    std::size_t used = 0;
    while (b < e) {
        const std::size_t w = width(s[b]);
        if ((double)used + (double)w * 0.5 > (double)want) break;
        used += w;
        b = step(s, b);
    }
    return b;
}

int kind(unsigned char c) { return std::isalnum(c) || c == '_' || c >= 0x80 ? 1 : std::isspace(c) ? 2 : 3; }

ImU32 colour(Level level) {
    if (level == Level::err) return IM_COL32(255, 89, 89, 255);
    if (level == Level::warn) return IM_COL32(255, 217, 77, 255);
    return IM_COL32(212, 212, 212, 255);
}
} // namespace

void Output::sync() {
    const LogView view = log_view();
    if (view.epoch != epoch_) {
        epoch_ = view.epoch;
        lines_.clear();
        rows_.clear();
        seen_ = 0;
        anchor_ = cursor_ = Pos{};
    }
    if (view.size <= seen_) return;
    const std::vector<Line> fresh = lines_from(seen_);
    seen_ += fresh.size();
    for (const Line& l : fresh) {
        std::size_t b = 0;
        while (true) {
            const std::size_t e = l.text.find('\n', b);
            std::string piece = l.text.substr(b, e == std::string::npos ? std::string::npos : e - b);
            piece.erase(std::remove(piece.begin(), piece.end(), '\r'), piece.end());
            lines_.push_back({ l.level, std::move(piece) });
            wrap(lines_.size() - 1);
            if (e == std::string::npos) break;
            b = e + 1;
        }
    }
}

void Output::wrap(std::size_t line) {
    const std::string& s = lines_[line].text;
    std::size_t b = 0;
    do {
        std::size_t e = b;
        std::size_t used = 0;
        while (e < s.size()) {
            const std::size_t w = width(s[e]);
            if (used + w > cols_ && e > b) break;
            used += w;
            e = step(s, e);
        }
        rows_.push_back({ line, b, e });
        b = e;
    } while (b < s.size());
}

void Output::rewrap() {
    rows_.clear();
    for (std::size_t i = 0; i < lines_.size(); ++i) wrap(i);
}

std::string Output::selected() const {
    Pos a = anchor_;
    Pos b = cursor_;
    if (b.line < a.line || (b.line == a.line && b.off < a.off)) std::swap(a, b);
    std::string out;
    for (std::size_t l = a.line; l <= b.line && l < lines_.size(); ++l) {
        const std::string& t = lines_[l].text;
        const std::size_t from = l == a.line ? std::min(a.off, t.size()) : 0;
        const std::size_t to = l == b.line ? std::min(b.off, t.size()) : t.size();
        if (to > from) out.append(t, from, to - from);
        if (l != b.line) out.push_back('\n');
    }
    return out;
}

void Output::select_all() {
    if (lines_.empty()) return;
    anchor_ = Pos{};
    cursor_ = Pos{ lines_.size() - 1, lines_.back().text.size() };
}

void Output::select_word(Pos p) {
    const std::string& t = lines_[p.line].text;
    if (t.empty()) return;
    std::size_t at = std::min(p.off, t.size() - 1);
    const int k = kind((unsigned char)t[at]);
    std::size_t b = at;
    std::size_t e = at + 1;
    while (b > 0 && kind((unsigned char)t[b - 1]) == k) --b;
    while (e < t.size() && kind((unsigned char)t[e]) == k) ++e;
    anchor_ = Pos{ p.line, b };
    cursor_ = Pos{ p.line, e };
}

void Output::copy() const {
    if (has_selection()) ImGui::SetClipboardText(selected().c_str());
    else copy_all();
}

void Output::copy_all() const {
    std::string text;
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        if (i) text.push_back('\n');
        text += lines_[i].text;
    }
    ImGui::SetClipboardText(text.c_str());
}

void Output::clear() {
    clear_log();
    sync();
}

void Output::draw(const char* id, float width_px, float height_px) {
    ImGuiIO& io = ImGui::GetIO();
    const int frame = ImGui::GetFrameCount();
    if (frame - frame_ > 1) active_ = false;
    frame_ = frame;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(30, 30, 30, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::BeginChild(id, ImVec2(width_px, height_px), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar();
    ImGui::PushFont(ui::code_font ? ui::code_font : ImGui::GetFont(), 13.f);

    const float size = ImGui::GetFontSize();
    const float cw = ImGui::CalcTextSize("M").x;
    const float lh = std::floor(size) + 3.f;
    const float sb = ImGui::GetStyle().ScrollbarSize;
    const float pad = 6.f;
    const ImVec2 wpos = ImGui::GetWindowPos();
    const float vis_w = ImGui::GetWindowWidth();
    const float vis_h = ImGui::GetWindowHeight();
    const bool at_bottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.f;

    const std::size_t cols = std::max<std::size_t>(8, (std::size_t)((vis_w - sb - pad * 2.f) / cw));
    if (cols != cols_) {
        cols_ = cols;
        rewrap();
    }
    sync();

    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const ImVec2 origin(std::floor(cursor.x), std::floor(cursor.y));
    const float text_x = origin.x + pad;
    const int nrows = (int)rows_.size();

    ImGui::InvisibleButton("##hit", ImVec2(std::max(1.f, vis_w - sb), std::max(vis_h - sb, (float)nrows * lh + lh)));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    if (at_bottom && !ImGui::IsItemActive() && !has_selection()) ImGui::SetScrollHereY(1.f);

    auto mouse_pos = [&]() {
        const Row& row = rows_[(std::size_t)std::clamp((int)std::floor((io.MousePos.y - origin.y) / lh), 0, nrows - 1)];
        const std::size_t want = (std::size_t)std::max(0.f, std::floor((io.MousePos.x - text_x) / cw + 0.5f));
        return Pos{ row.line, advance(lines_[row.line].text, row.b, row.e, want) };
    };
    if (nrows > 0) {
        if (ImGui::IsItemActivated()) {
            active_ = true;
            const Pos p = mouse_pos();
            if (io.MouseClickedCount[ImGuiMouseButton_Left] >= 3) {
                anchor_ = Pos{ p.line, 0 };
                cursor_ = Pos{ p.line, lines_[p.line].text.size() };
            } else if (io.MouseClickedCount[ImGuiMouseButton_Left] == 2) {
                select_word(p);
            } else {
                cursor_ = p;
                if (!io.KeyShift) anchor_ = p;
            }
        } else if (ImGui::IsItemActive()) {
            cursor_ = mouse_pos();
            if (io.MousePos.y < wpos.y) ImGui::SetScrollY(ImGui::GetScrollY() - lh);
            else if (io.MousePos.y > wpos.y + vis_h) ImGui::SetScrollY(ImGui::GetScrollY() + lh);
        }
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) active_ = false;
    if (active_) {
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) select_all();
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) copy();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            anchor_ = cursor_;
            active_ = false;
        }
    }
    if (nrows > 0 && ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("##out_copy");
    if (ImGui::BeginPopup("##out_copy")) {
        if (ImGui::MenuItem("copy")) copy();
        ImGui::EndPopup();
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float scroll_y = ImGui::GetScrollY();
    const int first = std::max(0, (int)(scroll_y / lh) - 1);
    const int last = std::min(nrows - 1, (int)((scroll_y + vis_h) / lh) + 1);
    const bool selecting = has_selection();
    Pos a = anchor_;
    Pos b = cursor_;
    if (b.line < a.line || (b.line == a.line && b.off < a.off)) std::swap(a, b);
    for (int r = first; r <= last; ++r) {
        const Row& row = rows_[(std::size_t)r];
        const Line& line = lines_[row.line];
        const float y = origin.y + (float)r * lh;
        if (selecting && row.line >= a.line && row.line <= b.line) {
            const std::size_t from = std::clamp(row.line == a.line ? a.off : (std::size_t)0, row.b, row.e);
            const std::size_t to = std::clamp(row.line == b.line ? b.off : line.text.size(), row.b, row.e);
            const bool last_row = r + 1 >= nrows || rows_[(std::size_t)r + 1].line != row.line;
            const float x0 = text_x + (float)cells(line.text, row.b, from) * cw;
            float x1 = text_x + (float)cells(line.text, row.b, to) * cw;
            if (row.line < b.line && last_row) x1 += cw;
            if (x1 > x0) dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + lh), IM_COL32(38, 79, 120, 255));
        }
        if (row.e > row.b) dl->AddText(font, size, ImVec2(text_x, y + std::floor((lh - size) * 0.5f)), colour(line.level), line.text.data() + row.b, line.text.data() + row.e);
    }

    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}
} // namespace cheat::luavm::panel
