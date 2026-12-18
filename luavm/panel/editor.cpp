#include "editor.h"
#include "../../ui/imgui_ui.h"

#include "../../../gui/imgui/imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace cheat::luavm::panel {
namespace {
const ImU32 k_colours[] = {
    IM_COL32(212, 212, 212, 255), IM_COL32(197, 134, 192, 255), IM_COL32(86, 156, 214, 255), IM_COL32(181, 206, 168, 255),
    IM_COL32(206, 145, 120, 255), IM_COL32(106, 153, 85, 255), IM_COL32(78, 201, 176, 255), IM_COL32(220, 220, 170, 255),
    IM_COL32(156, 220, 254, 255), IM_COL32(212, 212, 212, 255),
};

void append_utf8(std::string& out, unsigned c) {
    if (c < 0x80) {
        out.push_back((char)c);
    } else if (c < 0x800) {
        out.push_back((char)(0xC0 | (c >> 6)));
        out.push_back((char)(0x80 | (c & 0x3F)));
    } else if (c < 0x10000) {
        out.push_back((char)(0xE0 | (c >> 12)));
        out.push_back((char)(0x80 | ((c >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (c & 0x3F)));
    } else {
        out.push_back((char)(0xF0 | (c >> 18)));
        out.push_back((char)(0x80 | ((c >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((c >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (c & 0x3F)));
    }
}
} // namespace

Editor::Editor() { code_.set_text("print(\"hello\")\n"); }

void Editor::set(const std::string& s) { code_.set_text(s); follow_ = true; }

void Editor::clear() {
    code_.select_all();
    code_.erase(false, ImGui::GetTime());
    follow_ = true;
}

void Editor::keys(double now) {
    ImGuiIO& io = ImGui::GetIO();
    const bool ctrl = io.KeyCtrl;
    const bool shift = io.KeyShift;
    auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, true); };
    bool acted = false;
    std::string typed;
    for (int i = 0; i < io.InputQueueCharacters.Size; ++i) {
        const unsigned c = (unsigned)io.InputQueueCharacters[i];
        if (c >= 32 && c != 127) append_utf8(typed, c);
    }
    if (!typed.empty()) {
        code_.insert(typed, 1, now);
        acted = true;
    }
    if (ctrl && pressed(ImGuiKey_A)) {
        code_.select_all();
        acted = true;
    }
    if (ctrl && pressed(ImGuiKey_C)) ImGui::SetClipboardText((code_.has_selection() ? code_.selected() : code_.current_line()).c_str());
    if (ctrl && pressed(ImGuiKey_X)) {
        if (code_.has_selection()) {
            ImGui::SetClipboardText(code_.selected().c_str());
            code_.erase(false, now);
        } else {
            ImGui::SetClipboardText(code_.current_line().c_str());
            code_.cut_line(now);
        }
        acted = true;
    }
    if (ctrl && pressed(ImGuiKey_V)) {
        if (const char* clip = ImGui::GetClipboardText()) code_.insert(Code::clean(clip), 7, now);
        acted = true;
    }
    if (ctrl && pressed(ImGuiKey_Z)) {
        if (shift) code_.redo();
        else code_.undo();
        acted = true;
    }
    if (ctrl && pressed(ImGuiKey_Y)) {
        code_.redo();
        acted = true;
    }
    if (pressed(ImGuiKey_LeftArrow)) {
        code_.move_left(ctrl, shift);
        acted = true;
    }
    if (pressed(ImGuiKey_RightArrow)) {
        code_.move_right(ctrl, shift);
        acted = true;
    }
    if (pressed(ImGuiKey_UpArrow)) {
        code_.move_vertical(-1, shift);
        acted = true;
    }
    if (pressed(ImGuiKey_DownArrow)) {
        code_.move_vertical(1, shift);
        acted = true;
    }
    if (pressed(ImGuiKey_PageUp)) {
        code_.move_vertical(-page_, shift);
        acted = true;
    }
    if (pressed(ImGuiKey_PageDown)) {
        code_.move_vertical(page_, shift);
        acted = true;
    }
    if (pressed(ImGuiKey_Home)) {
        if (ctrl) code_.doc_start(shift);
        else code_.home(shift);
        acted = true;
    }
    if (pressed(ImGuiKey_End)) {
        if (ctrl) code_.doc_end(shift);
        else code_.end(shift);
        acted = true;
    }
    if (pressed(ImGuiKey_Backspace)) {
        code_.backspace(ctrl, now);
        acted = true;
    }
    if (pressed(ImGuiKey_Delete)) {
        code_.erase(ctrl, now);
        acted = true;
    }
    if (pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter)) {
        code_.newline(now);
        acted = true;
    }
    if (pressed(ImGuiKey_Tab)) {
        code_.tab(shift, now);
        acted = true;
    }
    if (pressed(ImGuiKey_Escape)) active_ = false;
    if (acted) {
        follow_ = true;
        blink_ = now;
    }
}

void Editor::draw(const char* id, float width, float height) {
    ImGuiIO& io = ImGui::GetIO();
    const int frame = ImGui::GetFrameCount();
    if (frame - frame_ > 1) active_ = false;
    frame_ = frame;
    const double now = ImGui::GetTime();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(30, 30, 30, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::BeginChild(id, ImVec2(width, height), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar();
    ImGui::PushFont(ui::code_font ? ui::code_font : ImGui::GetFont(), 13.f);

    const float size = ImGui::GetFontSize();
    const float cw = ImGui::CalcTextSize("M").x;
    const float lh = std::floor(size) + 3.f;
    const float sb = ImGui::GetStyle().ScrollbarSize;
    const ImVec2 wpos = ImGui::GetWindowPos();
    const float vis_w = ImGui::GetWindowWidth();
    const float vis_h = ImGui::GetWindowHeight();
    page_ = std::max(1, (int)((vis_h - sb) / lh) - 1);

    std::size_t nlines = code_.lines();
    int digits = 3;
    for (std::size_t n = nlines; n >= 1000; n /= 10) ++digits;
    const float gutter = std::floor(digits * cw) + 18.f;
    const float content_w = std::max(vis_w - sb, gutter + ((float)code_.max_cells() + 8.f) * cw);
    const float content_h = std::max(vis_h - sb, (float)nlines * lh + lh * 2.f);
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const ImVec2 origin(std::floor(cursor.x), std::floor(cursor.y));
    const float text_x = origin.x + gutter;

    ImGui::InvisibleButton("##hit", ImVec2(content_w, content_h));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    auto mouse_offset = [&]() {
        const int line = std::clamp((int)std::floor((io.MousePos.y - origin.y) / lh), 0, (int)nlines - 1);
        const int cell = std::max(0, (int)std::floor((io.MousePos.x - text_x) / cw + 0.5f));
        return code_.offset_at((std::size_t)line, (std::size_t)cell);
    };
    if (ImGui::IsItemActivated()) {
        active_ = true;
        const std::size_t pos = mouse_offset();
        code_.set_cursor(pos, io.KeyShift);
        if (io.MouseClickedCount[ImGuiMouseButton_Left] >= 2) code_.select_word(pos);
        blink_ = now;
    } else if (ImGui::IsItemActive()) {
        code_.set_cursor(mouse_offset(), true);
        blink_ = now;
        if (io.MousePos.y < wpos.y) ImGui::SetScrollY(ImGui::GetScrollY() - lh);
        else if (io.MousePos.y > wpos.y + vis_h) ImGui::SetScrollY(ImGui::GetScrollY() + lh);
        if (io.MousePos.x < wpos.x + gutter) ImGui::SetScrollX(ImGui::GetScrollX() - cw * 2.f);
        else if (io.MousePos.x > wpos.x + vis_w) ImGui::SetScrollX(ImGui::GetScrollX() + cw * 2.f);
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) active_ = false;
    if (active_) keys(now);

    nlines = code_.lines();
    const std::size_t cline = code_.line_of(code_.cursor());
    const std::size_t ccell = code_.cells(code_.line_start(cline), code_.cursor());
    if (follow_) {
        const float cy = (float)cline * lh;
        const float sy = ImGui::GetScrollY();
        if (cy < sy) ImGui::SetScrollY(cy);
        else if (cy + lh > sy + vis_h - sb) ImGui::SetScrollY(cy + lh - (vis_h - sb));
        const float cx = gutter + (float)ccell * cw;
        const float sx = ImGui::GetScrollX();
        if (cx < sx + gutter) ImGui::SetScrollX(std::max(0.f, cx - gutter));
        else if (cx + cw > sx + vis_w - sb) ImGui::SetScrollX(cx + cw * 3.f - (vis_w - sb));
        follow_ = false;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float scroll_y = ImGui::GetScrollY();
    const int first = std::max(0, (int)(scroll_y / lh) - 1);
    const int last = std::min((int)nlines - 1, (int)((scroll_y + vis_h) / lh) + 1);
    const std::size_t sel_b = code_.sel_begin();
    const std::size_t sel_e = code_.sel_end();
    std::vector<Token> toks;
    for (int l = first; l <= last; ++l) {
        const std::size_t ls = code_.line_start((std::size_t)l);
        const std::size_t le = code_.line_end((std::size_t)l);
        const float y = origin.y + (float)l * lh;
        if ((std::size_t)l == cline && !code_.has_selection()) dl->AddRectFilled(ImVec2(wpos.x, y), ImVec2(wpos.x + vis_w, y + lh), IM_COL32(255, 255, 255, 14));
        if (code_.has_selection() && sel_b <= le && sel_e > ls) {
            const float x0 = text_x + (float)code_.cells(ls, std::max(sel_b, ls)) * cw;
            float x1 = text_x + (float)code_.cells(ls, std::min(sel_e, le)) * cw;
            if (sel_e > le) x1 += cw;
            dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + lh), IM_COL32(38, 79, 120, 255));
        }
        code_.tokens((std::size_t)l, toks);
        std::size_t cell = 0;
        std::size_t pos = ls;
        const std::string& text = code_.text();
        for (const Token& t : toks) {
            cell += code_.cells(pos, t.b);
            const float x = text_x + (float)cell * cw;
            const std::size_t width_cells = code_.cells(t.b, t.e);
            pos = t.e;
            cell += width_cells;
            if (x > wpos.x + vis_w || x + (float)width_cells * cw < wpos.x) continue;
            if (text[t.b] == ' ') continue;
            dl->AddText(font, size, ImVec2(x, y + std::floor((lh - size) * 0.5f)), k_colours[t.colour], text.data() + t.b, text.data() + t.e);
        }
    }
    if (active_ && std::fmod(now - blink_, 1.0) < 0.6) {
        const float cx = text_x + (float)ccell * cw;
        const float cy = origin.y + (float)cline * lh;
        dl->AddRectFilled(ImVec2(cx, cy + 1.f), ImVec2(cx + 1.f, cy + lh - 1.f), IM_COL32(255, 255, 255, 255));
    }

    dl->AddRectFilled(wpos, ImVec2(wpos.x + gutter, wpos.y + vis_h), IM_COL32(37, 37, 38, 255));
    dl->AddLine(ImVec2(wpos.x + gutter, wpos.y), ImVec2(wpos.x + gutter, wpos.y + vis_h), IM_COL32(60, 60, 60, 255));
    for (int l = first; l <= last; ++l) {
        char number[16];
        std::snprintf(number, sizeof(number), "%d", l + 1);
        const float x = wpos.x + gutter - 10.f - ImGui::CalcTextSize(number).x;
        const float y = origin.y + (float)l * lh + std::floor((lh - size) * 0.5f);
        dl->AddText(font, size, ImVec2(x, y), (std::size_t)l == cline ? IM_COL32(200, 200, 200, 255) : IM_COL32(133, 133, 133, 255), number);
    }

    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}
} // namespace cheat::luavm::panel
