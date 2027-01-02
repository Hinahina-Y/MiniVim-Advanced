#include "Editor.hpp"
#include "Register.hpp"

#include <algorithm>
#include <cctype>
#include <exception>

// 处理寄存器相关逻辑，如复制黏贴
namespace sjtu
{
    void Register::Copy_into_Reg(const Buffer &buffer, Position start_pos, Position end_pos) // 复制[start,end)位置的值
    {
        if (end_pos < start_pos || start_pos == end_pos)
            return;
        reg_kind = RegKind::charReg; // 强制变为列型
        size_t row = start_pos.row_, index = 0;
        if (row == end_pos.row_)
        {
            std::string content = buffer.GetLineAt(row).substr(start_pos.column_, end_pos.column_ - start_pos.column_);
            if (!content.empty())
                reg2_.push_back(content);
            return;
        }
        while (row < end_pos.row_ && row < buffer.GetLineCount())
        {
            if (row == start_pos.row_)
                reg2_.push_back(buffer.GetLineAt(start_pos.row_).substr(start_pos.column_));
            else
                reg2_.push_back(buffer.GetLineAt(row));
            row++;
        }
        if (row < buffer.GetLineCount())
            reg2_.push_back(buffer.GetLineAt(row).substr(0, end_pos.column_));
        return;
    }
    void Register::Copy_into_Reg(const Buffer &buffer, size_t row_up, size_t row_down) // 复制[up,down)行的内容
    {
        reg_kind = RegKind::lineReg; // 强制变为行型
        if (row_down > buffer.GetLineCount())
        {
            row_down = buffer.GetLineCount();
        }
        for (size_t row = row_up; row < row_down; row++)
        {
            reg2_.push_back(buffer.GetLineAt(row));
        }
    }

    bool Register::Copy_into_Reg(const std::vector<std::string> &lines)
    {
        reg2_ = lines;
        return !lines.empty();
    }

    void Register::set_reg_kind(RegKind kind)
    {
        reg_kind = kind;
    }
    void Register::paste_outo_buffer(Buffer &buffer, Window &window, Position start_pos, size_t count = 1) const
    {
        if (reg_kind == RegKind::charReg) // char
        {
            window.SetCursor(buffer, start_pos, true);
            while (count > 0)
            {
                size_t index{0};
                while (index < reg2_.size())
                {
                    buffer.InsertString(window.GetCursor().row_, window.GetCursor().column_, reg2_[index]);
                    window.SetCursor(buffer, {window.GetCursor().row_, std::max(window.GetCursor().column_ + reg2_[index].size(),(size_t)1)-1}, true);
                    if (index + 1 < reg2_.size())
                    {
                        buffer.SplitLine(window.GetCursor().row_, window.GetCursor().column_);
                        window.ApplyMotion(buffer, Motion::Go_Down_Line, 1);
                    }
                    index++;
                }
                count--;
            }
            return;
        }
        if (reg_kind == RegKind::lineReg) // line
        {
            for (size_t count_i = 0; count_i < count; count_i++)
            {
                buffer.InsertLines(start_pos.row_ + count_i * reg2_.size(), reg2_);
            }
            return;
        }
    }

    std::vector<KeyEvent> Register::GetPlaybackKeys() const
    {
        if (reg_kind == RegKind::MotionReg)
            return reg1_;
        std::vector<KeyEvent> keys;
        for (size_t line = 0; line < reg2_.size(); line++)
        {
            for (char c : reg2_[line])
            {
                if (c == '\n' || c == '\r')
                    keys.push_back({KeyCode::Enter, 0});
                else if (c == '\x1b')
                    keys.push_back({KeyCode::Escape, 0});
                else if (c == '\x7f' || c == '\b')
                    keys.push_back({KeyCode::Backspace, 0});
                else
                    keys.push_back(KeyEvent::Character(c));
            }
            if (line + 1 < reg2_.size() || reg_kind == RegKind::lineReg)
                keys.push_back({KeyCode::Enter, 0});
        }
        return keys;
    }

    std::vector<std::string> Register::MacroTextLines() const
    {
        std::vector<std::string> lines(1);
        for (const KeyEvent &key : reg1_)
        {
            switch (key.code_)
            {
            case KeyCode::Character:
                lines.back().push_back(key.value_);
                break;
            case KeyCode::Enter:
                lines.emplace_back();
                break;
            case KeyCode::Escape:
                lines.back().push_back('\x1b');
                break;
            case KeyCode::Backspace:
            case KeyCode::Delete:
                lines.back().push_back('\x7f');
                break;
            default:
                break;
            }
        }
        return lines;
    }

    bool Register::Execute_copy(Buffer &buffer, Window &window, EditorAction editoraction)
    {
        Window temporary_window = window;
        size_t count{1};
        reg2_.clear();
        if (editoraction.count_.has_value())
        {
            count = *editoraction.count_;
        }
        switch (*editoraction.type_)
        {
        case ActionType::Ordinary:
            switch (*editoraction.motion_)
            {
            case Motion::Go_Copy:
            case Motion::Go_Delete: // Go_Delete处理dd
                set_reg_kind(RegKind::lineReg);
                Copy_into_Reg(buffer, window.GetCursor().row_, window.GetCursor().row_ + count);
                return !(reg2_.empty());
            case Motion::Down:
                set_reg_kind(RegKind::lineReg);
                Copy_into_Reg(buffer, window.GetCursor().row_, window.GetCursor().row_ + count + 1);
                return !(reg2_.empty());
            case Motion::Up:
                set_reg_kind(RegKind::lineReg);
                window.ApplyMotion(buffer, Motion::Up, count);
                window.SetCursor(buffer, window.GetCursor(), false);
                Copy_into_Reg(buffer, window.GetCursor().row_, temporary_window.GetCursor().row_ + 1);
                return !(reg2_.empty());
            case Motion::Left:
            case Motion::Right:
            case Motion::Goto_Front:
            case Motion::Goto_Back:
            case Motion::Goto_First_Noblank:
            case Motion::Goto_First_NonSpace:
            case Motion::Left_allow_crossline:
                set_reg_kind(RegKind::charReg);
                temporary_window.ApplyMotion(buffer, *editoraction.motion_, count);
                if (temporary_window.GetCursor() < window.GetCursor())
                {
                    std::swap(temporary_window, window);
                }
                Copy_into_Reg(buffer, window.GetCursor(), temporary_window.GetCursor());
                if (temporary_window.GetCursor() < window.GetCursor())
                    window.SetCursor(buffer, temporary_window.GetCursor(), false);
                return !(reg2_.empty());
            default:
                break;
            }
            break;

        case ActionType::word:
        case ActionType::WORD:
            switch (*editoraction.motion_)
            {
            case Motion::Left:
            case Motion::Right:
            case Motion::Up:
            case Motion::Down:
            {
                set_reg_kind(RegKind::charReg);
                Motion effective_motion = *editoraction.motion_;
                bool special_cw = editoraction.into_mode_ == Mode::Insert && effective_motion == Motion::Right;
                if (special_cw)
                {
                    const std::string &line = buffer.GetLineAt(window.GetCursor().row_);
                    bool on_blank = window.GetCursor().column_ >= line.size() || line[window.GetCursor().column_] == ' ' || line[window.GetCursor().column_] == '\t';
                    special_cw = !on_blank;
                }
                if (special_cw)
                {
                    const std::string &line = buffer.GetLineAt(window.GetCursor().row_);
                    bool isWORD = *editoraction.type_ == ActionType::WORD;
                    int current_type = Assist::WordJudge(line[window.GetCursor().column_], isWORD);
                    bool at_word_end = window.GetCursor().column_ + 1 >= line.size() ||
                                       Assist::WordJudge(line[window.GetCursor().column_ + 1], isWORD) != current_type;
                    if (!at_word_end)
                        temporary_window.ApplyMoveword(buffer, Motion::Down, isWORD, 1);
                    if (count > 1)
                    {
                        Position endpoint = temporary_window.GetCursor();
                        for (size_t remaining = count - 1; remaining > 0; remaining--)
                        {
                            size_t column = endpoint.column_ + 1;
                            const std::string &line = buffer.GetLineAt(endpoint.row_);
                            while (column < line.size() && Assist::WordJudge(line[column], *editoraction.type_ == ActionType::WORD) == 0)
                                column++;
                            if (column >= line.size())
                            {
                                endpoint = {buffer.GetLineCount() - 1, buffer.GetLineAt(buffer.GetLineCount() - 1).size() - 1};
                                break;
                            }
                            size_t end_column = column;
                            while (end_column + 1 < line.size() && Assist::WordJudge(line[end_column + 1], *editoraction.type_ == ActionType::WORD) != 0)
                                end_column++;
                            endpoint = {endpoint.row_, end_column};
                        }
                        temporary_window.SetCursor(buffer, endpoint, true);
                    }
                    effective_motion = Motion::Down;
                }
                else
                    temporary_window.ApplyMoveword(buffer, effective_motion, *editoraction.type_ == ActionType::WORD, count);
                if (temporary_window.GetCursor() < window.GetCursor())
                {
                    Position temp_cursor;
                    temp_cursor = window.GetCursor();
                    window.SetCursor(buffer, temporary_window.GetCursor(), true);
                    temporary_window.SetCursor(buffer, temp_cursor, true);
                }
                Position end_pos = temporary_window.GetCursor();
                if (special_cw || effective_motion == Motion::Down)
                    end_pos.column_++;
                Copy_into_Reg(buffer, window.GetCursor(), end_pos);
                window.SetCursor(buffer, window.GetCursor(), false);
                return !(reg2_.empty());
            }
            }
            break;
        case ActionType::To:
        case ActionType::Max:
            set_reg_kind(RegKind::lineReg);
            temporary_window.ApplyJumpto(buffer, *editoraction.motion_, *editoraction.type_, count);
            if (temporary_window.GetCursor() < window.GetCursor())
            {
                Position temp_cursor;
                temp_cursor = window.GetCursor();
                window.SetCursor(buffer, temporary_window.GetCursor(), false);
                temporary_window.SetCursor(buffer, temp_cursor, true);
            }
            Copy_into_Reg(buffer, window.GetCursor().row_, temporary_window.GetCursor().row_ + 1);
            return !(reg2_.empty());
        case ActionType::Match:
            set_reg_kind(RegKind::charReg);
            Position match_pos = window.Parenthesis_Matching(buffer);
            if (match_pos.row_ == buffer.GetLineCount())
            {
                return false;
            }
            if (match_pos < window.GetCursor())
            {
                Position temp_cursor = match_pos;
                match_pos = window.GetCursor();
                window.SetCursor(buffer, temp_cursor, true);
            }
            else
            {
                match_pos.column_ + 1;
            }
            Copy_into_Reg(buffer, window.GetCursor(), match_pos);
            window.SetCursor(buffer, window.GetCursor(), false);
            return !(reg2_.empty());
        }
        return false;
    }

    void Register::PlaceLinewiseCursor(Buffer &buffer, Window &window, size_t row)
    {
        const std::string &line = buffer.GetLineAt(row);
        size_t column = 0;
        while (column < line.size() && (line[column] == ' ' || line[column] == '\t'))
            column++;
        if (column == line.size() && !line.empty())
            column = line.size() - 1;
        window.SetCursor(buffer, {row, column}, false);
        window.SetCurswant(line, column);
    }

    void Register::Execute_paste(Buffer &buffer, Window &window, EditorAction editoraction)
    {
        if (reg_kind == RegKind::MotionReg)
        {
            if (reg1_.empty())
                return;
            Register temporary;
            temporary.reg_kind = RegKind::charReg;
            temporary.reg2_ = MacroTextLines();
            temporary.Execute_paste(buffer, window, editoraction);
            return;
        }
        size_t count = {1};
        if (editoraction.count_.has_value())
            count = *editoraction.count_;
        if (reg_kind == RegKind::charReg)
        {
            if (editoraction.motion_ == Motion::Left)
                paste_outo_buffer(buffer, window, window.GetCursor(), count);
            else if (editoraction.motion_ == Motion::Right)
                paste_outo_buffer(buffer, window, {window.GetCursor().row_, window.GetCursor().column_ + 1}, count);
        }
        if (reg_kind == RegKind::lineReg)
        {
            if (reg2_.empty())
                return;
            if (editoraction.motion_ == Motion::Left)
            {
                size_t first_row = window.GetCursor().row_;
                paste_outo_buffer(buffer, window, window.GetCursor(), count);
                PlaceLinewiseCursor(buffer, window, first_row);
            }
            else if (editoraction.motion_ == Motion::Right)
            {
                size_t first_row = window.GetCursor().row_ + 1;
                paste_outo_buffer(buffer, window, {first_row, window.GetCursor().column_}, count);
                PlaceLinewiseCursor(buffer, window, first_row);
            }
        }
        window.SetCursor(buffer, window.GetCursor(), false);
    }

    void Register::Record_key(KeyEvent key)
    {
        reg1_.push_back(key);
    }

    KeyEvent Register::Get_key()
    {
        reg1_ptr++;
        return reg1_[reg1_ptr - 1];
    }

    bool Register::Finished()
    {
        return reg1_ptr >= reg1_.size();
    }

    void Register::Reset_ptr()
    {
        reg1_ptr = 0;
    }

    void Register::ClearRecord()
    {
        reg1_.clear();
        reg2_.clear();
        reg1_ptr = 0;
        reg_kind = RegKind::MotionReg;
    }

    void Register::Remove_back()
    {
        if (reg1_.size() > 0 && reg1_[reg1_.size() - 1].code_ == KeyCode::Character && reg1_[reg1_.size() - 1].value_ == 'q')
        {
            reg1_.pop_back();
        }
    }

    void Register::addRegister(Register &&register1)
    {
        if (register1.reg_kind == RegKind::MotionReg)
        {
            reg_kind = RegKind::MotionReg;
            reg1_ = std::move(register1.reg1_);
            reg2_.clear();
            reg1_ptr = 0;
        }
        else
        {
            reg_kind = register1.reg_kind;
            reg2_ = std::move(register1.reg2_);
            reg1_.clear();
            reg1_ptr = 0;
        }
    }

} // namespace sjtu
