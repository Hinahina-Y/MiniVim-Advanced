#include "Window.hpp"
#include "TextLayout.hpp"

#include <algorithm>
#include <cctype>
#include <vector>

namespace sjtu
{

    namespace Assist // 一些辅助函数
    {
        int WordJudge(char c, bool rule_type) // 0word 1WORD
        {
            if (c == ' ' || c == '\r' || c == '\n' || c == '\t')
            {
                return 0;
            }
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')
            {
                return 1;
            }
            if (rule_type)
            {
                return 1;
            }
            return 2;
        }
        int Braces(char c)
        {
            switch (c)
            {
            case '(':
                return 1;
            case ')':
                return -1;
            case '[':
                return 2;
            case ']':
                return -2;
            case '{':
                return 3;
            case '}':
                return -3;
            default:
                return 0;
            }
            return 0;
        }
        char ShiftLetterCase(char c)
        {
            if (c >= 'a' && c <= 'z')
                return c - 'a' + 'A';
            if (c >= 'A' && c <= 'Z')
                return c - 'A' + 'a';
            return c;
        }
    }

    namespace
    {
        Position LastCharacter(const Buffer &buffer)
        {
            size_t row = buffer.GetLineCount() - 1;
            const std::string &line = buffer.GetLineAt(row);
            return {row, line.empty() ? 0 : line.size() - 1};
        }

        std::vector<Position> CollectWordStarts(const Buffer &buffer, bool rule_type)
        {
            std::vector<Position> positions;
            for (size_t row = 0; row < buffer.GetLineCount(); row++)
            {
                const std::string &line = buffer.GetLineAt(row);
                if (line.empty())
                {
                    positions.push_back({row, 0});
                    continue;
                }
                size_t column = 0;
                while (column < line.size())
                {
                    int type = Assist::WordJudge(line[column], rule_type);
                    if (type == 0)
                    {
                        column++;
                        continue;
                    }
                    positions.push_back({row, column});
                    while (column < line.size() && Assist::WordJudge(line[column], rule_type) == type)
                        column++;
                }
            }
            return positions;
        }

        std::vector<Position> CollectWordEnds(const Buffer &buffer, bool rule_type, bool include_empty)
        {
            std::vector<Position> positions;
            for (size_t row = 0; row < buffer.GetLineCount(); row++)
            {
                const std::string &line = buffer.GetLineAt(row);
                if (line.empty())
                {
                    if (include_empty)
                        positions.push_back({row, 0});
                    continue;
                }
                size_t column = 0;
                while (column < line.size())
                {
                    int type = Assist::WordJudge(line[column], rule_type);
                    if (type == 0)
                    {
                        column++;
                        continue;
                    }
                    while (column < line.size() && Assist::WordJudge(line[column], rule_type) == type)
                        column++;
                    positions.push_back({row, column - 1});
                }
            }
            return positions;
        }

        void IndentLine(Buffer &buffer, size_t row, bool is_indent)
        {
            const std::string &line = buffer.GetLineAt(row);
            if (line.empty())
                return;
            size_t leading = 0;
            while (leading < line.size() && (line[leading] == ' ' || line[leading] == '	'))
                leading++;
            size_t width = BufferColumnToRenderColumn(line, leading);
            size_t new_width = is_indent ? width + 4 : (width > 4 ? width - 4 : 0);
            buffer.EraseIndent(row, width);
            if (new_width > 0)
                buffer.InsertCharacters(row, 0, ' ', new_width);
        }

        std::vector<Position> CollectSearchMatches(const Buffer &buffer, const std::string &pattern)
        {
            std::vector<Position> matches;
            if (pattern.empty())
                return matches;
            for (size_t row = 0; row < buffer.GetLineCount(); row++)
            {
                const std::string &line = buffer.GetLineAt(row);
                size_t start = 0;
                while (start < line.size())
                {
                    size_t found = line.find(pattern, start);
                    if (found == std::string::npos)
                        break;
                    matches.push_back({row, found});
                    start = found + 1;
                }
            }
            return matches;
        }

        Position SelectSearchMatch(const std::vector<Position> &matches, const Position &cursor, Motion motion, size_t count)
        {
            const size_t total = matches.size();
            std::vector<size_t> order;
            order.reserve(total);
            if (motion == Motion::Right_allow_crossline)
            {
                for (size_t i = 0; i < total; i++)
                    if (cursor < matches[i])
                        order.push_back(i);
                for (size_t i = 0; i < total; i++)
                    if (matches[i] < cursor)
                        order.push_back(i);
                for (size_t i = 0; i < total; i++)
                    if (matches[i] == cursor)
                        order.push_back(i);
            }
            else
            {
                for (size_t i = total; i-- > 0;)
                    if (matches[i] < cursor)
                        order.push_back(i);
                for (size_t i = total; i-- > 0;)
                    if (cursor < matches[i])
                        order.push_back(i);
                for (size_t i = total; i-- > 0;)
                    if (matches[i] == cursor)
                        order.push_back(i);
            }
            size_t wanted = (count == 0 ? 1 : count) - 1;
            return matches[order[wanted % total]];
        }
    } // namespace

    void Window::Resize(ScreenSize terminal_size)
    {
        // 底部留一行给命令或提示,其余作为正文区域;正文行数和列数都至少取1
        // 修改视口即可
        viewport_.columns_ = std::max(terminal_size.columns_, (size_t)1);
        viewport_.rows_ = std::max(terminal_size.rows_ - 1, (size_t)1);
    }

    void Window::ApplyMotion(const Buffer &buffer, Motion motion)
    {
        ApplyMotion(buffer, motion, 1);
    }

    bool Window::ApplyMotion(const Buffer &buffer, Motion motion, size_t count, bool allow_line_end)
    {
        // 1. 根据方向调用对应的移动函数,Basic中每次移动一步,在Advanced中你可以改变count/添加别的case
        // 2. 将行列限制在Normal模式的合法范围内(Buffer应始终至少有一行)
        // 3. 调整视口,让移动后的光标可见(EnsureCursorVisible)
        if (count == 0)
            count = 1;
        if (MotionFailed(buffer, motion, count))
            return false;
        size_t old_top = viewport_.top_;
        switch (motion)
        {
        case Motion::Left:
            MoveLeft(buffer, count);
            break;
        case Motion::Right:
            MoveRight(buffer, count);
            if (!allow_line_end)
            {
                const std::string &line = buffer.GetLineAt(cursor_.row_);
                if (line.empty())
                    cursor_.column_ = 0;
                else if (cursor_.column_ >= line.size())
                    cursor_.column_ = line.size() - 1;
            }
            break;
        case Motion::Down:
            MoveDown(buffer, count);
            break;
        case Motion::Up:
            MoveUp(buffer, count);
            break;
        case Motion::Goto_Front:
            MoveLeft(buffer, cursor_.column_);
            desired_column_=0;
            break;
        case Motion::Goto_Back:
        {
            MoveRight(buffer, buffer.GetLineAt(cursor_.row_).size());
            size_t steps = std::min(count - 1, buffer.GetLineCount() - 1 - cursor_.row_);
            cursor_.row_ += steps;
            const std::string &line = buffer.GetLineAt(cursor_.row_);
            MoveRight(buffer, line.size());
            if (!allow_line_end)
            {
                if (line.empty())
                    cursor_.column_ = 0;
                else if (cursor_.column_ >= line.size())
                    cursor_.column_ = line.size() - 1;
            }
            desired_column_ = (size_t)1 << 28;
            break;
        }
        case Motion::Go_Down_Line: // 这项我们要求只在光标在行末调用
            if (cursor_.row_ + 1 != buffer.GetLineCount())
            {
                MoveLeft(buffer, cursor_.column_);
                MoveDown(buffer, 1);
            }
            break;
        case Motion::Go_Up_Line: // 这项我们要求只在光标在行首调用
            if (cursor_.row_ != 0)
            {
                MoveUp(buffer, 1);
                MoveRight(buffer, buffer.GetLineAt(cursor_.row_).size());
            }
            break;
        case Motion::Goto_First_Noblank:
            MoveLeft(buffer, cursor_.column_);
            while (cursor_.column_ < buffer.GetLineAt(cursor_.row_).size() && (buffer.GetLineAt(cursor_.row_)[cursor_.column_] == ' ' || buffer.GetLineAt(cursor_.row_)[cursor_.column_] == '\t'))
            {
                cursor_.column_++;
            }
            break;
        case Motion::Goto_First_NonSpace:
        {
            const std::string &line = buffer.GetLineAt(cursor_.row_);
            size_t column = 0;
            while (column < line.size() && line[column] == ' ')
                column++;
            if (column == line.size() && !line.empty())
                column = line.size() - 1;
            cursor_.column_ = column;
            desired_column_ = CursorRenderColumn(line, column);
            break;
        }
        case Motion::Left_allow_crossline:
            while (count--)
            {
                if (cursor_.column_ == 0)
                {
                    if (cursor_.row_ > 0)
                    {
                        MoveUp(buffer, 1);
                        MoveRight(buffer, buffer.GetLineAt(cursor_.row_).size());
                    }
                    else
                    {
                        return true;
                    }
                }
                else
                {
                    MoveLeft(buffer, 1);
                }
            }
            break;
        case Motion::Right_allow_crossline:
            while (count--)
            {
                if (cursor_.column_ + 1 >= buffer.GetLineAt(cursor_.row_).size())
                {
                    if (cursor_.row_ + 1 < buffer.GetLineCount())
                    {
                        MoveDown(buffer, 1);
                        MoveLeft(buffer, cursor_.column_);
                    }
                    else
                    {
                        return true;
                    }
                }
                else
                {
                    MoveRight(buffer, 1);
                }
            }
            break;
        }

        EnsureCursorVisible(buffer);
        SmartScrollAfterMotion(buffer, old_top);
        return true;
    }

    bool Window::MotionFailed(const Buffer &buffer, Motion motion, size_t count)
    {
        if (count == 0)
            count = 1;
        if (motion == Motion::Goto_Back && count > 1 && cursor_.row_ + 1 >= buffer.GetLineCount())
        {
            desired_column_ = (size_t)1 << 28;
            return true;
        }
        return false;
    }

    void Window::ApplyMoveword(const Buffer &buffer, Motion motion, bool rule_type, size_t count) // 0word 1WORD
    {
        if (count == 0)
            count = 1;
        Position origin = cursor_;
        Position target = origin;
        if (motion == Motion::Right || motion == Motion::Down)
        {
            std::vector<Position> positions;
            if (motion == Motion::Right)
                positions = CollectWordStarts(buffer, rule_type);
            else
                positions = CollectWordEnds(buffer, rule_type, false);
            auto it = std::upper_bound(positions.begin(), positions.end(), origin);
            if (it == positions.end())
            {
                target = LastCharacter(buffer);
            }
            else
            {
                size_t remain = positions.end() - it;
                if (count <= remain)
                    target = *(it + (count - 1));
                else
                    target = LastCharacter(buffer);
            }
        }
        else if (motion == Motion::Up || motion == Motion::Left)
        {
            std::vector<Position> positions;
            if (motion == Motion::Up)
                positions = CollectWordStarts(buffer, rule_type);
            else
                positions = CollectWordEnds(buffer, rule_type, true);
            auto it = std::lower_bound(positions.begin(), positions.end(), origin);
            if (it == positions.begin())
            {
                target = {0, 0};
            }
            else
            {
                --it;
                size_t remain = it - positions.begin() + 1;
                if (count <= remain)
                    target = *(it - (count - 1));
                else
                    target = {0, 0};
            }
        }
        SetCursor(buffer, target, false);
        desired_column_ = BufferColumnToRenderColumn(buffer.GetLineAt(cursor_.row_), cursor_.column_);
    }

    void Window::ApplyJumpto(const Buffer &buffer, Motion motion, ActionType type, size_t count) // 跳转至
    {
        if (count == 0)
            count = 1;
        size_t old_top = viewport_.top_;
        switch (type)
        {
        case ActionType::Ordinary:
        case ActionType::To:
            switch (motion)
            {
            case Motion::Down:
                if (count == 0 || count > 100)
                    throw std::runtime_error("WRONG counts");
                count = (buffer.GetLineCount() / 100) * count + ((buffer.GetLineCount() % 100) * count + 99) / 100;
                [[fallthrough]];
            case Motion::Goto_First_Noblank:
                SetCursorToFirstNoblank(buffer, count - 1);
                break;
            }
            break;
        case ActionType::Max:
            switch (motion)
            {
            case Motion::Goto_First_Noblank:
                SetCursorToFirstNoblank(buffer, buffer.GetLineCount() - 1);
                break;
            }
            break;
        }
        SmartScrollAfterMotion(buffer, old_top);
    }

    bool Window::ApplyShift(Buffer &buffer, Motion motion, size_t count)
    {
        bool changed = false;
        while (cursor_.column_ < buffer.GetLineAt(cursor_.row_).size() && count > 0)
        {
            char original = buffer.GetLineAt(cursor_.row_)[cursor_.column_];
            char flipped = Assist::ShiftLetterCase(original);
            if (flipped != original)
            {
                buffer.ReplaceCharacter(cursor_.row_, cursor_.column_, flipped);
                changed = true;
            }
            count--;
            cursor_.column_++;
        }
        SetCursor(buffer, cursor_, false);
        if (!buffer.GetLineAt(cursor_.row_).empty())
            SetCurswant(buffer.GetLineAt(cursor_.row_), cursor_.column_);
        return changed;
    }

    void Window::ApplyReplace(Buffer &buffer, char c, Position start_pos, Position end_pos)
    {
        SetCursor(buffer,start_pos,true);
        size_t steps{0};//防止一些奇妙的死循环
        while(cursor_<end_pos&&steps<=Count_MAX)
        {
            if(cursor_.row_<buffer.GetLineCount()&&cursor_.column_<buffer.GetLineAt(cursor_.row_).size())
                buffer.ReplaceCharacter(cursor_.row_,cursor_.column_,c);
            ApplyMotion(buffer,Motion::Right, 1);
            steps++;
            if(cursor_.row_+1==buffer.GetLineCount()&&cursor_.column_==buffer.GetLineAt(cursor_.row_).size())//end_pos在界外
                break;
        }
    }

    void Window::DeleteCharacters(Buffer &buffer, Motion motion, size_t count)
    {
        Position previous_cursor_{cursor_};
        switch (motion)
        {
        case Motion::Left:
            ApplyMotion(buffer, motion, count);
            buffer.EraseCharacters(cursor_.row_, cursor_.column_, previous_cursor_.column_);
            break;
        case Motion::Right:
            ApplyMotion(buffer, motion, count);
            buffer.EraseCharacters(cursor_.row_, previous_cursor_.column_, cursor_.column_);
            SetCursor(buffer, previous_cursor_, false);
            break;
        case Motion::Left_allow_crossline:
            ApplyMotion(buffer, motion, count);
            buffer.EraseCharacters(cursor_.row_, cursor_.column_, previous_cursor_.row_, previous_cursor_.column_);
            break;
        }
    }


    void Window::SetCursorToFirstNoblank(const Buffer &buffer, size_t row)
    {
        if (row >= buffer.GetLineCount())
            row = buffer.GetLineCount() - 1;
        const std::string &line = buffer.GetLineAt(row);
        size_t column = 0;
        while (column < line.size() && (line[column] == ' ' || line[column] == '\t'))
            column++;
        if (column == line.size() && !line.empty())
            column = line.size() - 1;
        SetCursor(buffer, {row, column}, false);
        desired_column_ = CursorRenderColumn(line, column);
    }

    void Window::DeleteLineRange(Buffer &buffer, size_t first_row, size_t end_row, bool Is_Change)
    {
        size_t line_count = buffer.GetLineCount();
        if (first_row >= line_count || end_row <= first_row)
            return;
        if (end_row > line_count)
            end_row = line_count;
        bool all = first_row == 0 && end_row == line_count;
        buffer.EraseLines(first_row, end_row);
        if (Is_Change)
        {
            if (!all)
                buffer.InsertLines(first_row, std::vector<std::string>{""});
            size_t row = std::min(first_row, buffer.GetLineCount() - 1);
            SetCursor(buffer, {row, 0}, true);
            desired_column_ = 0;
        }
        else
        {
            SetCursorToFirstNoblank(buffer, std::min(first_row, buffer.GetLineCount() - 1));
        }
    }

    void Window::ApplyDelete(Buffer &buffer, Motion motion, std::optional<ActionType> type, size_t count, bool Is_Change)
    {
        if (!type.has_value())
            return;

        switch (*type)
        {
        case ActionType::Ordinary:
        {
            switch (motion)
            {
            case Motion::Go_Delete:
            {
                size_t first_row = cursor_.row_;
                DeleteLineRange(buffer, first_row, first_row + count, Is_Change);
                break;
            }
            case Motion::Goto_Back: // D/C
                buffer.EraseLines(cursor_.row_ + 1, cursor_.row_ + count);
                buffer.EraseCharacters(cursor_.row_, cursor_.column_, buffer.GetLineAt(cursor_.row_).size());
                break;
            case Motion::Goto_Front:
                buffer.EraseCharacters(cursor_.row_, 0, cursor_.column_);
                SetCursor(buffer, {cursor_.row_, 0}, false);
                break;
            case Motion::Goto_First_Noblank:
            case Motion::Goto_First_NonSpace:
            {
                Position previous_cursor_ = cursor_;
                ApplyMotion(buffer, motion, 1);
                Position target = cursor_;
                if (target != previous_cursor_)
                {
                    Position start = target < previous_cursor_ ? target : previous_cursor_;
                    Position end = target < previous_cursor_ ? previous_cursor_ : target;
                    buffer.EraseCharacters(start.row_, start.column_, end.row_, end.column_);
                    SetCursor(buffer, start, false);
                }
                break;
            }
            case Motion::Left:
            case Motion::Right:
            case Motion::Left_allow_crossline:
                DeleteCharacters(buffer, motion, count);
                break;
            case Motion::Up:
            {
                if (cursor_.row_ == 0)
                    break;
                size_t first_row = count >= cursor_.row_ ? 0 : cursor_.row_ - count;
                DeleteLineRange(buffer, first_row, cursor_.row_ + 1, Is_Change);
                break;
            }
            case Motion::Down:
            {
                if (cursor_.row_ + 1 >= buffer.GetLineCount())
                    break;
                size_t first_row = cursor_.row_;
                DeleteLineRange(buffer, first_row, first_row + count + 1, Is_Change);
                break;
            }
            }
            break;
        }
        case ActionType::word:
        case ActionType::WORD:
        {
            Position previous_cursor_{cursor_};
            bool isWORD = *type == ActionType::WORD;
            bool special_cw = Is_Change && motion == Motion::Right;
            if (special_cw)
            {
                const std::string &line = buffer.GetLineAt(cursor_.row_);
                bool on_blank = cursor_.column_ >= line.size() || line[cursor_.column_] == ' ' || line[cursor_.column_] == '\t';
                special_cw = !on_blank;
            }
            if (special_cw)
            {
                const std::string &line = buffer.GetLineAt(cursor_.row_);
                int current_type = Assist::WordJudge(line[cursor_.column_], isWORD);
                bool at_word_end = cursor_.column_ + 1 >= line.size() ||
                                   Assist::WordJudge(line[cursor_.column_ + 1], isWORD) != current_type;
                if (!at_word_end)
                    ApplyMoveword(buffer, Motion::Down, isWORD, 1);
                if (count > 1)
                {
                    Position endpoint = cursor_;
                    for (size_t remaining = count - 1; remaining > 0 && endpoint.row_ < buffer.GetLineCount(); remaining--)
                    {
                        size_t column = endpoint.column_ + 1;
                        const std::string &line = buffer.GetLineAt(endpoint.row_);
                        while (column < line.size() && Assist::WordJudge(line[column], isWORD) == 0)
                            column++;
                        if (column >= line.size())
                        {
                            endpoint = {buffer.GetLineCount() - 1, buffer.GetLineAt(buffer.GetLineCount() - 1).size() - 1};
                            break;
                        }
                        size_t end_column = column;
                        while (end_column + 1 < line.size() && Assist::WordJudge(line[end_column + 1], isWORD) != 0)
                            end_column++;
                        endpoint = {endpoint.row_, end_column};
                    }
                    SetCursor(buffer, endpoint, false);
                }
                if (previous_cursor_ < cursor_)
                {
                    buffer.EraseCharacters(previous_cursor_.row_, previous_cursor_.column_, cursor_.row_, cursor_.column_ + 1);
                    cursor_ = previous_cursor_;
                    SetCursor(buffer, previous_cursor_, Is_Change);
                }
                else if (previous_cursor_ == cursor_)
                {
                    buffer.EraseCharacters(previous_cursor_.row_, previous_cursor_.column_, previous_cursor_.row_, previous_cursor_.column_ + 1);
                    SetCursor(buffer, previous_cursor_, Is_Change);
                }
                break;
            }
            switch (motion)
            {
            case Motion::Left:
            case Motion::Up:
                ApplyMoveword(buffer, motion, isWORD, count);
                if (cursor_ < previous_cursor_)
                {
                    buffer.EraseCharacters(cursor_.row_, cursor_.column_, previous_cursor_.row_, previous_cursor_.column_);
                    SetCursor(buffer, cursor_, false);
                }
                break;
            case Motion::Right:
                ApplyMoveword(buffer, motion, isWORD, count);
                if (previous_cursor_ < cursor_)
                {
                    buffer.EraseCharacters(previous_cursor_.row_, previous_cursor_.column_, cursor_.row_, cursor_.column_);
                    SetCursor(buffer, previous_cursor_, false);
                }
                break;
            case Motion::Down:
                ApplyMoveword(buffer, motion, isWORD, count);
                buffer.EraseCharacters(previous_cursor_.row_, previous_cursor_.column_, cursor_.row_, cursor_.column_ + 1);
                SetCursor(buffer, previous_cursor_, false);
                break;
            }
            break;
        }
        case ActionType::To:
        case ActionType::Max:
        {
            Position previous_cursor_ = cursor_;
            ApplyJumpto(buffer, motion, *type, count);
            Position start = previous_cursor_ < cursor_ ? previous_cursor_ : cursor_;
            Position end = previous_cursor_ < cursor_ ? cursor_ : previous_cursor_;
            DeleteLineRange(buffer, start.row_, end.row_ + 1, Is_Change);
            break;
        }
        case ActionType::Delete: // Del
        {
            if (motion == Motion::Right)
                DeleteCharacters(buffer, motion, count);
            break;
        }
        case ActionType::Match:
        {
            Position previous_cursor_{cursor_};
            Position match_pos = Parenthesis_Matching(buffer);
            if (match_pos.row_ >= buffer.GetLineCount())
            {
                throw std::runtime_error("Error:Patterns not found");
                return;
            }
            if (previous_cursor_ < match_pos)
            {
                std::swap(match_pos, previous_cursor_);
            }
            buffer.EraseCharacters(match_pos.row_, match_pos.column_, previous_cursor_.row_, previous_cursor_.column_ + 1);
            SetCursor(buffer, match_pos, false);
            break;
        }
        }
    }

    void Window::ApplyIndentRange(Buffer &buffer, size_t first_row, size_t last_row, bool Is_Indent)
    {
        if (first_row > last_row)
            std::swap(first_row, last_row);
        if (first_row >= buffer.GetLineCount())
            return;
        if (last_row >= buffer.GetLineCount())
            last_row = buffer.GetLineCount() - 1;
        for (size_t row = first_row; row <= last_row; row++)
            IndentLine(buffer, row, Is_Indent);
        const std::string &line = buffer.GetLineAt(first_row);
        size_t column = 0;
        if (!line.empty())
        {
            while (column < line.size() && line[column] == ' ')
                column++;
            if (column == line.size())
                column = line.size() - 1;
        }
        SetCursor(buffer, {first_row, column}, false);
        desired_column_ = CursorRenderColumn(line, column);
    }

    void Window::ApplyIndent(Buffer &buffer, Motion motion, std::optional<ActionType> type, bool Is_Indent, size_t count) // 处理缩进> <
    {
        if (!type.has_value())
            return;
        if (count == 0)
            count = 1;
        Position origin = cursor_;
        Position target = origin;
        bool linewise = false;
        bool inclusive = false;

        if (*type == ActionType::Ordinary)
        {
            if (motion == Motion::Go_Indent)
            {
                size_t last_row = std::min(origin.row_ + count - 1, buffer.GetLineCount() - 1);
                ApplyIndentRange(buffer, origin.row_, last_row, Is_Indent);
                return;
            }
            if (motion == Motion::Down && origin.row_ + 1 >= buffer.GetLineCount())
                return;
            if (motion == Motion::Up && origin.row_ == 0)
                return;
            Window temporary = *this;
            temporary.SetCursor(buffer, origin, false);
            if (!temporary.ApplyMotion(buffer, motion, count))
                return;
            target = temporary.GetCursor();
            if (motion == Motion::Up || motion == Motion::Down)
                linewise = true;
            else if (motion == Motion::Goto_Back)
                inclusive = true;
        }
        else if (*type == ActionType::word || *type == ActionType::WORD)
        {
            Window temporary = *this;
            temporary.SetCursor(buffer, origin, false);
            temporary.ApplyMoveword(buffer, motion, *type == ActionType::WORD, count);
            target = temporary.GetCursor();
            if (motion == Motion::Down || motion == Motion::Left)
                inclusive = true;
        }
        else if (*type == ActionType::To || *type == ActionType::Max)
        {
            Window temporary = *this;
            temporary.SetCursor(buffer, origin, false);
            temporary.ApplyJumpto(buffer, motion, *type, count);
            target = temporary.GetCursor();
            linewise = true;
        }
        else if (*type == ActionType::Match)
        {
            target = Parenthesis_Matching(buffer);
            if (target.row_ >= buffer.GetLineCount())
                return;
            inclusive = true;
        }
        else
            return;

        Position start = origin;
        Position end = target;
        if (end < start)
            std::swap(start, end);
        if (!linewise && !inclusive && start == end)
            return;
        size_t first_row = start.row_;
        size_t last_row = end.row_;
        if (!linewise && !inclusive && end.row_ > start.row_ && end.column_ == 0)
            last_row = end.row_ - 1;
        if (first_row > last_row)
            return;
        last_row = std::min(last_row, buffer.GetLineCount() - 1);
        ApplyIndentRange(buffer, first_row, last_row, Is_Indent);
    }

    Position Window::Parenthesis_Matching(const Buffer &buffer) const // 从光标所在处开始进行括号匹配,返回匹配的位置，不支持换行匹配,若没有匹配位置，返回最大行,0.
    {
        Window temporary_window;
        temporary_window.SetCursor(buffer, cursor_, true);
        std::string_view line = buffer.GetLineAt(cursor_.row_);
        size_t index = cursor_.column_;
        Motion motion;
        int matching_type{0};
        int matching_sum{0};
        while (index < line.size() && Assist::Braces(line[index]) == 0)
            index++;
        if (index < line.size() && Assist::Braces(line[index]) != 0)
        {
            matching_type = std::abs(Assist::Braces(line[index]));
            matching_sum = Assist::Braces(line[index]) / matching_type;
        }
        else
            return {buffer.GetLineCount(), 0};
        if (matching_sum < 0)
            motion = Motion::Left_allow_crossline;
        else
            motion = Motion::Right_allow_crossline;
        temporary_window.SetCursor(buffer, {cursor_.row_, index}, false);
        while (matching_sum != 0) // 开始匹配
        {
            temporary_window.ApplyMotion(buffer, motion, 1);
            line = buffer.GetLineAt(temporary_window.GetCursor().row_);
            if (temporary_window.cursor_.column_ < line.size() && matching_type == std::abs(Assist::Braces(line[temporary_window.GetCursor().column_])))
            {
                matching_sum += Assist::Braces(line[temporary_window.GetCursor().column_]) / matching_type;
            }
            if (!((Position){0, 0} < temporary_window.GetCursor()) || (temporary_window.GetCursor().row_ + 1 >= buffer.GetLineCount() && temporary_window.GetCursor().column_ + 1 >= line.size()))
            {
                break;
            }
        }
        if (matching_sum != 0)
        {
            return {buffer.GetLineCount(), 0};
        }
        return temporary_window.GetCursor();
    }

    Position Window::String_searching(const Buffer &buffer, Motion motion, std::string search_string)
    {
        std::vector<Position> matches = CollectSearchMatches(buffer, search_string);
        if (matches.empty())
            return {buffer.GetLineCount(), 0};
        return SelectSearchMatch(matches, cursor_, motion, 1);
    }

    void Window::ApplySearch(Buffer &buffer, Motion motion, std::string search_string, size_t count)
    {
        std::vector<Position> matches = CollectSearchMatches(buffer, search_string);
        if (matches.empty())
            throw std::runtime_error("Error:Patterns could not be found!");
        size_t old_top = viewport_.top_;
        Position find_pos = SelectSearchMatch(matches, cursor_, motion, count);
        SetCursor(buffer, find_pos, false);
        SmartScrollAfterMotion(buffer, old_top);
        SetCurswant(buffer.GetLineAt(find_pos.row_), find_pos.column_);
    }

    void Window::EnsureCursorVisible(const Buffer &buffer)
    {
        // 1. 光标高于或低于可见区域时,调整top_,使光标刚好进入区域
        // 2. 把光标的字符下标换算成显示列,再用相同思路调整left_
        if (cursor_.row_ < viewport_.top_)
        {
            viewport_.top_ = cursor_.row_;
        }
        else if (cursor_.row_ >= viewport_.top_ + viewport_.rows_)
        {
            viewport_.top_ = cursor_.row_ - viewport_.rows_ + 1;
        }
        size_t displayed_column = CursorRenderColumn(buffer.GetLineAt(cursor_.row_), cursor_.column_);
        if (displayed_column < viewport_.left_)
        {
            viewport_.left_ = displayed_column;
        }
        else if (displayed_column >= viewport_.left_ + viewport_.columns_)
        {
            viewport_.left_ = displayed_column - viewport_.columns_ + 1;
        }
    }

    void Window::SmartScrollAfterMotion(const Buffer &buffer, size_t old_top)
    {
        // Vim 式滚动：光标被移出视口时，若需要的最小滚动距离超过半屏，
        // 则把目标行放到视口中间；否则只滚动最小距离。
        if (cursor_.row_ < old_top)
        {
            size_t min_top = cursor_.row_;
            size_t distance = old_top - min_top;
            size_t threshold = (viewport_.rows_ + 1) / 2;
            if (distance > threshold)
            {
                size_t center = (viewport_.rows_ - 1) / 2;
                size_t centered_top = cursor_.row_ > center ? cursor_.row_ - center : 0;
                size_t max_top = buffer.GetLineCount() > viewport_.rows_ ? buffer.GetLineCount() - viewport_.rows_ : 0;
                viewport_.top_ = std::min(centered_top, max_top);
            }
            else
            {
                viewport_.top_ = min_top;
            }
        }
        else if (cursor_.row_ >= old_top + viewport_.rows_)
        {
            size_t min_top = cursor_.row_ - viewport_.rows_ + 1;
            size_t distance = min_top - old_top;
            size_t threshold = (viewport_.rows_ + 1) / 2;
            if (distance > threshold)
            {
                size_t center = (viewport_.rows_ - 1) / 2;
                size_t centered_top = cursor_.row_ > center ? cursor_.row_ - center : 0;
                size_t max_top = buffer.GetLineCount() > viewport_.rows_ ? buffer.GetLineCount() - viewport_.rows_ : 0;
                viewport_.top_ = std::min(centered_top, max_top);
            }
            else
            {
                viewport_.top_ = min_top;
            }
        }
    }

    void Window::AdjustViewport(const Buffer &buffer, Motion motion, ActionType type, size_t count, bool Has_Count)
    {
        const size_t scroll_step = Has_Count ? count : std::max<size_t>(1, viewport_.rows_ / 2);
        switch (type)
        {
        case ActionType::Ordinary:
        {
            switch (motion)
            {
            case Motion::Up:
                if (viewport_.top_ > count)
                    viewport_.top_ -= count;
                else
                    viewport_.top_ = 0;
                if (cursor_.row_ >= viewport_.top_ + viewport_.rows_)
                    MoveUp(buffer, cursor_.row_ - (viewport_.top_ + viewport_.rows_ - 1));
                SetCursor(buffer, cursor_, false);
                break;
            case Motion::Down:
                if (viewport_.top_ + count < buffer.GetLineCount())
                    viewport_.top_ += count;
                else
                    viewport_.top_ = buffer.GetLineCount() - 1;
                if (cursor_.row_ < viewport_.top_)
                    MoveDown(buffer, viewport_.top_ - cursor_.row_);
                SetCursor(buffer, cursor_, false);
                break;
            case Motion::Go_Up_Line:
                if (viewport_.top_ > count * viewport_.rows_)
                {
                    viewport_.top_ -= count * viewport_.rows_;
                    cursor_.row_ -= count * viewport_.rows_;
                }
                else
                {
                    cursor_.row_ -= viewport_.top_;
                    viewport_.top_ = 0;
                }
                SetCursor(buffer, cursor_, false);
                break;
            case Motion::Go_Down_Line:
                if (viewport_.top_ + count * viewport_.rows_ < buffer.GetLineCount())
                {
                    viewport_.top_ += count * viewport_.rows_;
                    cursor_.row_ += count * viewport_.rows_;
                }
                else
                {
                    cursor_.row_ = buffer.GetLineCount() - 1;
                    viewport_.top_ = buffer.GetLineCount() - 1;
                }
                SetCursor(buffer, cursor_, false);
                break;
            }
            break;
        }
        case ActionType::Half:
        {
            switch (motion)
            {
            case Motion::Go_Up_Line:
                MoveUp(buffer, scroll_step);
                if (viewport_.top_ > scroll_step)
                    viewport_.top_ -= scroll_step;
                else
                    viewport_.top_ = 0;
                SetCursor(buffer, cursor_, false);
                break;
            case Motion::Go_Down_Line:
            {
                MoveDown(buffer, scroll_step);
                size_t max_top = buffer.GetLineCount() > viewport_.rows_ ? buffer.GetLineCount() - viewport_.rows_ : 0;
                viewport_.top_ = std::min(viewport_.top_ + scroll_step, max_top);
                SetCursor(buffer, cursor_, false);
                break;
            }
            case Motion::Goto_First_Noblank:
            {
                size_t center = (viewport_.rows_ - 1) / 2;
                viewport_.top_ = cursor_.row_ > center ? cursor_.row_ - center : 0;
                break;
            }
            }
            break;
        }
        case ActionType::Max:
        {
            if (motion == Motion::Goto_First_Noblank)
                viewport_.top_ = cursor_.row_;
            break;
        }
        case ActionType::Min:
            if (motion == Motion::Goto_First_Noblank)
            {
                if (viewport_.rows_ > cursor_.row_)
                    viewport_.top_ = 0;
                else
                    viewport_.top_ = cursor_.row_ + 1 - viewport_.rows_;
            }
            break;
        }
    }

    void Window::Renew_Lastparser(char lastparser)
    {
        if (!Last_parser_.has_value())
        {
            Last_parser_ = "";
        }
        Last_parser_ = *Last_parser_ + std::string(1, lastparser);
    }

    void Window::Renew_Lastparser()
    {
        Last_parser_.reset();
    }

    std::string Window::GetBottomValue() const
    {
        std::string bottom_value = "";
        if (Last_parser_.has_value())
        {
            bottom_value = *Last_parser_;
        }
        return bottom_value;
    }

    std::optional<std::string> Window::GetLastparser() const
    {
        return Last_parser_;
    }

    const Position &Window::GetCursor() const
    {
        // 返回当前光标位置的只读引用
        return cursor_;
    }

    const Position &Window::GetAnchor() const
    {
        // 返回当前光标位置的只读引用
        return anchor_;
    }

    const Viewport &Window::GetViewport() const
    {
        // 返回当前可见区域的只读引用,供Renderer绘制
        return viewport_;
    }

    void Window::SetAnchor(Position position)
    {
        anchor_ = position;
    }

    void Window::SetCursorSmart(const Buffer &buffer, Position position, bool allow_line_end)
    {
        size_t old_top = viewport_.top_;
        SetCursor(buffer, position, allow_line_end);
        SmartScrollAfterMotion(buffer, old_top);
    }

    void Window::SetCursor(const Buffer &buffer, Position position, bool allow_line_end)
    {
        // 1. 先限制行号,再根据该行长度和allow_line_end限制列号
        // 2. 用新位置更新上下移动时的目标显示列
        // 3. 调整视口,保证光标可见
        if (position.row_ >= buffer.GetLineCount())
        {
            position.row_ = buffer.GetLineCount() - 1;
        }
        std::string line = buffer.GetLineAt(position.row_);
        if (position.column_ > line.size())
        {
            position.column_ = line.size();
        }
        if (line.size() == position.column_ && !allow_line_end && position.column_ != 0)
        {
            position.column_ -= 1;
        }
        cursor_ = position;
        EnsureCursorVisible(buffer);
    }

    void Window::SetCurswant(const std::string& line,size_t buffer_column)
    {
        desired_column_=CursorRenderColumn(line,buffer_column);
    }

    void Window::MoveLeft(const Buffer &buffer, std::size_t count)
    {
        // 向左移动count个字符,最多到行首,并更新目标显示列
        if (count != 0 && cursor_.column_ != 0)
        {
            desired_column_ = 0;
        }
        if (cursor_.column_ >= count)
        {
            cursor_.column_ -= count;
        }
        else
        {
            cursor_.column_ = 0;
        }
        return;
    }

    void Window::MoveRight(const Buffer &buffer, std::size_t count)
    {
        // 向右移动count个字符,最多到最后一个字符,并更新目标显示列
        if (count != 0 && cursor_.column_ != buffer.GetLineAt(cursor_.row_).size())
        {
            desired_column_ = 0;
        }
        if (cursor_.column_ + count <= buffer.GetLineAt(cursor_.row_).size())
        {
            cursor_.column_ += count;
        }
        else
        {
            cursor_.column_ = buffer.GetLineAt(cursor_.row_).size();
        }
        return;
    }

    void Window::MoveUp(const Buffer &buffer, std::size_t count)
    {
        // 先算目标行,最多到第一行,再将期望的显示列换算成目标行的字符下标
        // 经过短行时不要更新desired_screen_column_,这样继续移动到长行时能回到原来的列
        const std::string &line_old = buffer.GetLineAt(cursor_.row_);
        if (cursor_.row_ >= count)
        {
            cursor_.row_ -= count;
        }
        else
        {
            cursor_.row_ = 0;
        }
        const std::string &line_new = buffer.GetLineAt(cursor_.row_);
        size_t Row_Length = line_new.size();
        if (desired_column_ == 0)
        {
            desired_column_ = CursorRenderColumn(line_old, cursor_.column_);
        }
        cursor_.column_ = std::min(RenderColumnToBufferColumn(line_new, desired_column_), Row_Length);
        return;
    }

    void Window::MoveDown(const Buffer &buffer, std::size_t count)
    {
        // 先算目标行,最多到最后一行,再根据desired_screen_column_寻找目标字符
        // 与向上移动一样,保留期望显示列
        const std::string &line_old = buffer.GetLineAt(cursor_.row_);
        if (cursor_.row_ + count < buffer.GetLineCount())
        {
            cursor_.row_ += count;
        }
        else
        {
            cursor_.row_ = buffer.GetLineCount() - 1;
        }
        const std::string &line_new = buffer.GetLineAt(cursor_.row_);
        size_t Row_Length = line_new.size();
        if (desired_column_ == 0)
        {
            desired_column_ = CursorRenderColumn(line_old, cursor_.column_);
        }
        cursor_.column_ = std::min(RenderColumnToBufferColumn(line_new, desired_column_), Row_Length);
        return;
    }

} // namespace sjtu
