#include "Editor.hpp"
#include "TextLayout.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <time.h>
// 以下提示均可用于Basic部分的实现,部分函数在Advanced部分中需要修改
// 在该文件中,有些函数我们完整保留了正确的实现,有些函数去掉了一些,其余的完全需要你自己填写
// 我选择按row,column都0-first,对需要部分(已知只有Terminal)我会加1.
namespace sjtu
{

    namespace
    {
        // 匿名namespace,提供了只给当前文件使用的辅助函数

        bool IsCommandAbbreviation(const std::string &value, const std::string &full)
        {
            return !value.empty() && value.size() <= full.size() && full.compare(0, value.size(), value) == 0;
        }

        std::string Trim(std::string value)
        {
            // 去掉字符串两端的空白,保留中间的内容;全部是空白时返回空字符串
            // 你可以分别从两端找到第一个非空白字符,注意反向迭代器转回正向迭代器时的边界
            int l = 0, r = value.size() - 1;
            while (l <= r && std::isspace(value[l]))
            {
                l++;
            }
            while (r >= l && std::isspace(value[r]))
            {
                r--;
            }
            if (r < l)
            {
                return "";
            }
            return value.substr(l, r - l + 1);
        }

        // 判断是否为ASCII可打印字符,Tab由插入模式另外处理
        bool IsPrintable(char value) { return value >= 0x20U && value < 0x7FU; }

    } // namespace

    // 用path初始化文件缓冲区,Terminal构造时会准备好终端输入环境
    Editor::Editor(const std::filesystem::path &path) : buffer_(path), terminal_() {};

    void Editor::Run()
    {
        // 每轮先刷新画面,再读取并处理一个按键;退出循环后清屏
        while (running_)
        {
            RefreshScreen();
            if (!playback_stack_.empty()) // 执行宏
            {
                if (Processmacro())
                    continue;
            }
            ProcessKey(terminal_.ReadKey());
        }
        terminal_.ClearScreen();
    }

    // 返回编辑器是否还需要继续运行
    bool Editor::IsRunning() const noexcept { return false; }

    void Editor::RefreshScreen()
    {
        // 1. 获取终端大小(GetScreenSize),更新窗口可显示的范围,并让光标落在可见区域内
        // 2. 把当前模式、命令和提示打包成RenderState
        // 3. 让Renderer生成一帧字符串,再交给Terminal输出
        // 这里是你唯一需要调用Terminal中的接口的地方,请调用WriteOutput
        window_.Resize(terminal_.GetScreenSize());
        window_.EnsureCursorVisible(buffer_);
        terminal_.WriteOutput(renderer_.Render(buffer_, window_, RenderState{mode_, command_, message_, recording_name.has_value() ? "recording @" + std::string(1, *recording_name) : "", command_cursor, commandline_mode_}));
    }

    void Editor::Largely_Reset()
    {
        window_.Renew_Lastparser();
        normal_parser_.Reset();
        editoraction_ = {};
    }

    void Editor::CapturePreEditBuffer()
    {
        pre_edit_lines_.clear();
        pre_edit_lines_.reserve(buffer_.GetLineCount());
        for (size_t row = 0; row < buffer_.GetLineCount(); row++)
            pre_edit_lines_.push_back(buffer_.GetLineAt(row));
        has_pre_edit_capture_ = true;
        line_snapshot_override_ = false;
    }

    bool Editor::Processmacro()
    {
        while (!playback_stack_.empty())
        {
            PlaybackFrame &frame = playback_stack_.back();
            if (frame.keys.empty())
            {
                playback_stack_.pop_back();
                continue;
            }
            if (frame.index >= frame.keys.size())
            {
                frame.index = 0;
                if (frame.remaining > 1)
                {
                    frame.remaining--;
                }
                else
                {
                    playback_stack_.pop_back();
                    continue;
                }
            }
            KeyEvent key = frame.keys[frame.index++];
            executing_macro_key_ = true;
            ProcessKey(key);
            executing_macro_key_ = false;
            return true;
        }
        has_pre_edit_capture_ = false;
        if (macro_has_effective_)
            DealUndoList(macro_restore_pos_, true);
        macro_has_effective_ = false;
        macro_restore_pos_ = {0, 0};
        return false;
    }

    void Editor::ProcessKey(KeyEvent key)
    {
        // 1. (可选)先处理所有模式都能使用的Ctrl-Q,用于紧急退出
        // 2. 按当前模式分发给命令行或插入模式的处理函数 (完成)
        // 3. Normal模式下清除旧提示,将按键交给parser,再执行生成的Action
        if (key.IsControl('Q'))
        {
            if (mode_ != Mode::CommandLine || (commandline_mode_[0] != '/' && commandline_mode_[0] != '?'))
            {
                running_ = false;
                return;
            }
        }
        if (undo_list.empty())
        {
            DealUndoList();
        }
        if (recording_name.has_value() && !executing_macro_key_)
        {
            recording_register_.Record_key(key); // 录制
        }
        switch (mode_)
        {
        case Mode::Normal:
            message_ = "";
            normal_parser_.SetMode(Mode::Normal);
            if (key.code_ == KeyCode::Character)
                window_.Renew_Lastparser(key.value_);
            if (Need_Arguments_) // 如果现在输入的字符是参数而不是操作
            {
                Execute_withArgument(key);
                break;
            }
            {
                EditorAction action = normal_parser_.Feed(key);
                if (action.kind_ == ActionKind::None && !normal_parser_.Pending())
                    window_.Renew_Lastparser();
                Execute(action);
            }
            break;
        case Mode::Insert:
            HandleInsert(key);
            break;
        case Mode::CommandLine:
            HandleCommandLine(key);
            break;
        case Mode::Visual:
        case Mode::Visual_Line:
            normal_parser_.SetMode(mode_);
            if (key.code_ == KeyCode::Character)
                window_.Renew_Lastparser(key.value_);
            if (key.code_ == KeyCode::Escape)
            {
                mode_ = Mode::Normal;
                normal_parser_.SetMode(mode_);
                window_.Renew_Lastparser();
                break;
            }
            if (Need_Arguments_) // 如果现在输入的字符是参数而不是操作
            {
                Execute_withArgument(key);
                break;
            }
            HandleVisual(key);
            break;
        }
    }

    void Editor::Execute(const EditorAction &action)
    {
        if (action.kind_ == ActionKind::None)
            return;
        editoraction_ = action;
        if (editoraction_.kind_ == ActionKind::Undefined)
        {
            Largely_Reset();
            return;
        }
        size_t count{1}, index{1};
        bool Modified = false;
        std::string s_line;
        Position now_cursor = window_.GetCursor();
        if (editoraction_.count_.has_value())
            count = *editoraction_.count_;

        bool check_motion = editoraction_.kind_ == ActionKind::Move || editoraction_.kind_ == ActionKind::Delete ||
                            editoraction_.kind_ == ActionKind::Copy || editoraction_.kind_ == ActionKind::Indent ||
                            editoraction_.kind_ == ActionKind::Unindent;
        bool motion_failed = false;
        if (check_motion && editoraction_.motion_.has_value())
        {
            motion_failed = window_.MotionFailed(buffer_, *editoraction_.motion_, count);
            if (editoraction_.type_ == ActionType::Ordinary)
            {
                if (*editoraction_.motion_ == Motion::Down && window_.GetCursor().row_ + 1 >= buffer_.GetLineCount())
                    motion_failed = true;
                if (*editoraction_.motion_ == Motion::Up && window_.GetCursor().row_ == 0)
                    motion_failed = true;
            }
        }
        if (motion_failed)
        {
            has_pre_edit_capture_ = false;
            Largely_Reset();
            return;
        }

        switch (editoraction_.kind_)
        {
        case ActionKind::Delete:
        case ActionKind::Paste:
        case ActionKind::MergeLine:
        case ActionKind::Shift:
        case ActionKind::Indent:
        case ActionKind::Unindent:
        case ActionKind::InsertBefore:
        case ActionKind::InsertAfter:
            CapturePreEditBuffer();
            break;
        default:
            has_pre_edit_capture_ = false;
            break;
        }

        // 根据Action的种类调用对应模块
        try
        {
            switch (editoraction_.kind_)
            {
            case ActionKind::None:
                return;
            case ActionKind::Waiting_Argument:
                Need_Arguments_ = true; // 需要参数
                return;
            case ActionKind::Move:
                // 交给Window吧
                if (!editoraction_.type_.has_value()) // 防止一些意外情况
                {
                    Largely_Reset();
                    message_ = "ERROR:UNKNOWN-Move (with no type).";
                    return;
                }
                switch (*editoraction_.type_)
                {
                case ActionType::Ordinary:
                    window_.ApplyMotion(buffer_, *editoraction_.motion_, count, false);
                    break;
                case ActionType::word:
                case ActionType::WORD:
                    window_.ApplyMoveword(buffer_, *editoraction_.motion_, *editoraction_.type_ == ActionType::WORD, count);
                    break;
                case ActionType::Match:
                    Position match_pos = window_.Parenthesis_Matching(buffer_);
                    if (match_pos.row_ < buffer_.GetLineCount())
                        window_.SetCursorSmart(buffer_, match_pos, false);
                    else
                        message_ = "Error:Patterns could not be found";
                    break;
                }
                window_.SetCursor(buffer_, window_.GetCursor(), false);
                Largely_Reset();
                return;
            case ActionKind::Undo: // 处理撤回
            case ActionKind::Redo: // 处理回退
                if (editoraction_.type_.has_value())
                {
                    switch (*editoraction_.type_)
                    {
                    case ActionType::Ordinary:
                        Handle_UndoAndRedo(editoraction_.kind_ == ActionKind::Redo);
                        break;
                    case ActionType::Line:
                        Handle_LineUndo();
                    }
                }
                return;
            case ActionKind::Replace:
                Need_Arguments_ = true; // 我们需要参数，所以这次处理不掉
                return;
            case ActionKind::Delete:
                if (editoraction_.motion_.has_value() && editoraction_.type_.has_value()) // 确定三个参数，1.向哪个方向删，2.以什么规则删 3.删多少（缺省为1)
                {
                    Register temporary_register;
                    if (temporary_register.Execute_copy(buffer_, window_, editoraction_))
                        register_[editoraction_.argument_name_].addRegister(std::move(temporary_register));                                     // 先把要删除的元素拷入寄存器
                    window_.SetCursor(buffer_, now_cursor, false);                                                                              // 光标复位
                    window_.ApplyDelete(buffer_, *editoraction_.motion_, editoraction_.type_, count, editoraction_.into_mode_ == Mode::Insert); // 真正的删除操作
                    Position after_delete = window_.GetCursor();
                    Position restore_pos = now_cursor;
                    bool linewise = false;
                    if (*editoraction_.type_ == ActionType::Ordinary)
                        linewise = (*editoraction_.motion_ == Motion::Go_Delete || *editoraction_.motion_ == Motion::Up || *editoraction_.motion_ == Motion::Down);
                    else if (*editoraction_.type_ == ActionType::To || *editoraction_.type_ == ActionType::Max)
                        linewise = true;
                    if (linewise)
                    {
                        size_t first_row = now_cursor.row_;
                        if (*editoraction_.type_ == ActionType::Ordinary)
                        {
                            if (*editoraction_.motion_ == Motion::Up)
                                first_row = now_cursor.row_ >= count ? now_cursor.row_ - count : 0;
                        }
                        else if (*editoraction_.type_ == ActionType::To)
                        {
                            if (*editoraction_.motion_ == Motion::Goto_First_Noblank)
                                first_row = std::min(now_cursor.row_, count > 0 ? count - 1 : 0);
                            else if (*editoraction_.motion_ == Motion::Down)
                            {
                                size_t target = (buffer_.GetLineCount() / 100) * count +
                                                ((buffer_.GetLineCount() % 100) * count + 99) / 100;
                                if (target > 0)
                                    target--;
                                first_row = std::min(now_cursor.row_, target);
                            }
                        }
                        if (editoraction_.into_mode_ == Mode::Insert)
                            restore_pos = {first_row, 0};
                        else if (first_row == now_cursor.row_)
                            restore_pos = {first_row, now_cursor.column_};
                        else
                            restore_pos = {first_row, 0};
                    }
                    else
                    {
                        bool command_start = false;
                        if (*editoraction_.type_ == ActionType::Ordinary)
                        {
                            if (*editoraction_.motion_ == Motion::Right || *editoraction_.motion_ == Motion::Goto_Back || *editoraction_.motion_ == Motion::Go_Delete)
                                command_start = true;
                        }
                        else if (*editoraction_.type_ == ActionType::word || *editoraction_.type_ == ActionType::WORD)
                        {
                            if (*editoraction_.motion_ == Motion::Right || *editoraction_.motion_ == Motion::Down)
                                command_start = true;
                        }
                        if (!command_start)
                            restore_pos = after_delete;
                    }
                    window_.SetCursor(buffer_, window_.GetCursor(), editoraction_.into_mode_ == Mode::Insert);
                    window_.EnsureCursorVisible(buffer_);
                    if (editoraction_.into_mode_ == Mode::Insert) // change
                    {
                        EnterInsert(window_.GetCursor());
                        insert_restore_pos_ = restore_pos;
                        insert_restore_custom_ = true;
                    }
                    else
                    {
                        DealUndoList(restore_pos);
                    }
                    Largely_Reset();
                }
                return;
            case ActionKind::Jump_To: // 确定3个参数 1.往什么方向跳跃 2.跳多少(缺省为1) 3.跳跃规则
                if (editoraction_.motion_.has_value() && editoraction_.type_.has_value())
                {
                    window_.ApplyJumpto(buffer_, *editoraction_.motion_, *editoraction_.type_, count);
                    window_.SetCursor(buffer_, window_.GetCursor(), false); // 保险手段，虽然理论上在ApplyJumpto里已经设置好了光标
                    window_.EnsureCursorVisible(buffer_);
                    Largely_Reset();
                }
                return;
            case ActionKind::Indent:
            case ActionKind::Unindent:
                if (editoraction_.motion_.has_value() && editoraction_.type_.has_value())
                {
                    window_.ApplyIndent(buffer_, *editoraction_.motion_, *editoraction_.type_, editoraction_.kind_ == ActionKind::Indent, count);
                    window_.SetCursor(buffer_, window_.GetCursor(), false);
                    window_.EnsureCursorVisible(buffer_);
                    DealUndoList({window_.GetCursor().row_, 0});
                    Largely_Reset();
                }
                return;
            case ActionKind::Copy:
                if (editoraction_.motion_.has_value() && editoraction_.type_.has_value())
                {
                    Register temporary_register;
                    if (temporary_register.Execute_copy(buffer_, window_, editoraction_))
                        register_[editoraction_.argument_name_].addRegister(std::move(temporary_register));
                    window_.EnsureCursorVisible(buffer_);
                    Largely_Reset();
                }
                return;
            case ActionKind::Paste:
                if (editoraction_.motion_.has_value() && editoraction_.type_.has_value())
                {
                    if (register_.find(editoraction_.argument_name_) != register_.end())
                    {
                        register_[editoraction_.argument_name_].Execute_paste(buffer_, window_, editoraction_);
                        window_.EnsureCursorVisible(buffer_);
                        DealUndoList(now_cursor);
                    }
                    else
                    {
                        message_ = "Error:Nothing in register " + std::string(1, editoraction_.argument_name_);
                    }
                    Largely_Reset();
                }
                return;
            case ActionKind::Recording:
                if (recording_name.has_value())
                {
                    recording_register_.Remove_back();
                    register_[*recording_name].addRegister(std::move(recording_register_));
                    last_recorded_name = recording_name;
                    recording_name = std::nullopt;
                    Largely_Reset();
                }
                else
                {
                    Need_Arguments_ = true;
                    return;
                }
                break;
            case ActionKind::Play:
                if (editoraction_.argument_name_ == '@')
                {
                    Execute_withArgument({KeyCode::Character, '@'});
                    return;
                }
                else
                {
                    Need_Arguments_ = true;
                    return;
                }
            case ActionKind::Mark:
                Need_Arguments_ = true; // 我们需要参数，所以这次处理不掉
                return;
            case ActionKind::Shift:
            {
                bool changed = window_.ApplyShift(buffer_, *editoraction_.motion_, count);
                if (changed)
                    DealUndoList(now_cursor);
                Largely_Reset();
                return;
            }
            case ActionKind::MergeLine: // 处理J
            {
                size_t first_row = window_.GetCursor().row_;
                size_t total = std::max<size_t>(2, count);
                size_t available = buffer_.GetLineCount() - first_row;
                if (available > 1)
                {
                    size_t merges = std::min(total, available) - 1;
                    size_t length_before_last = 0;
                    for (size_t i = 0; i < merges; i++)
                    {
                        if (i + 1 == merges)
                            length_before_last = buffer_.GetLineAt(first_row).size();
                        const std::string &next = buffer_.GetLineAt(first_row + 1);
                        size_t leading = 0;
                        while (leading < next.size() && (next[leading] == ' ' || next[leading] == '\t'))
                            leading++;
                        const std::string &current = buffer_.GetLineAt(first_row);
                        bool has_content = leading < next.size();
                        if (has_content && !current.empty() && current.back() != ' ' && current.back() != '\t' && next[leading] != ')')
                            buffer_.InsertCharacter(first_row, current.size(), ' ');
                        buffer_.EraseCharacters(first_row + 1, 0, leading);
                        buffer_.JoinLine(first_row);
                    }
                    const std::string &result = buffer_.GetLineAt(first_row);
                    size_t column = result.empty() ? 0 : std::min(length_before_last, result.size() - 1);
                    window_.SetCursor(buffer_, {first_row, column}, false);
                    window_.SetCurswant(result, column);
                    DealUndoList(now_cursor);
                }
                Largely_Reset();
                return;
            }
            case ActionKind::InsertBefore:
                // 进入InsertMode,Editor自己就有对应方法
                Insert_Keys_.clear();
                if (editoraction_.motion_.has_value())
                {
                    switch (*editoraction_.motion_)
                    {
                    case Motion::Up:
                        buffer_.SplitLine(now_cursor.row_, 0);
                        window_.SetCursor(buffer_, {now_cursor.row_, 0}, true);
                        break;
                    case Motion::Goto_First_Noblank:
                        window_.ApplyMotion(buffer_, *editoraction_.motion_, 1);
                        break;
                    default:
                        break;
                    }
                }
                EnterInsert(window_.GetCursor());
                if (editoraction_.motion_ == Motion::Up)
                {
                    insert_restore_pos_ = now_cursor;
                    insert_restore_custom_ = true;
                    line_snapshot_override_ = true;
                    line_snapshot_override_row_ = now_cursor.row_;
                    line_snapshot_override_content_.clear();
                    line_snapshot_override_column_ = 0;
                }
                return;
            case ActionKind::InsertAfter:
                // 从当前Char之后进入InsertMode
                // 特判:如果Buffer表示当前Cursor所在的行是空的怎么办?
                Insert_Keys_.clear();
                if (editoraction_.motion_.has_value())
                {
                    switch (*editoraction_.motion_)
                    {
                    case Motion::Down:
                        buffer_.SplitLine(now_cursor.row_ + 1, 0);
                        window_.SetCursor(buffer_, {now_cursor.row_ + 1, 0}, true);
                        Insert_Keys_.push_back({KeyCode::Enter, '\r'});
                        break;
                    case Motion::Goto_Back:
                        window_.ApplyMotion(buffer_, *editoraction_.motion_, 1);
                        break;
                    case Motion::Right:
                        window_.ApplyMotion(buffer_, Motion::Right, 1);
                    default:
                        break;
                    }
                }
                window_.SetCursor(buffer_, window_.GetCursor(), true);
                EnterInsert(window_.GetCursor());
                if (editoraction_.motion_ == Motion::Down)
                {
                    insert_restore_pos_ = now_cursor;
                    insert_restore_custom_ = true;
                    line_snapshot_override_ = true;
                    line_snapshot_override_row_ = now_cursor.row_ + 1;
                    line_snapshot_override_content_.clear();
                    line_snapshot_override_column_ = 0;
                }
                return;
            case ActionKind::EnterCommandLine:
                // 进入Command Mode
                // 记得清空当前的message之类的遗留状态
                message_ = "";
                command_ = "";
                commandline_mode_ = ":";
                mode_ = Mode::CommandLine;
                normal_parser_.Reset();
                editoraction_ = {};
                return;
            case ActionKind::ShiftMode:
            {
                message_ = "";
                Mode target_mode = editoraction_.into_mode_;
                bool has_count = editoraction_.count_.has_value();
                if (has_count && (target_mode == Mode::Visual || target_mode == Mode::Visual_Line))
                {
                    size_t count = *editoraction_.count_;
                    if (count == 0)
                        count = 1;
                    size_t selection_size = count;
                    if (last_visual_valid_)
                    {
                        target_mode = last_visual_mode_;
                        if (last_visual_size_ > Count_MAX / count)
                            selection_size = Count_MAX;
                        else
                            selection_size = last_visual_size_ * count;
                        if (selection_size == 0)
                            selection_size = 1;
                    }
                    Position anchor = window_.GetCursor();
                    mode_ = target_mode;
                    normal_parser_.SetMode(mode_);
                    window_.SetAnchor(anchor);
                    if (selection_size > 1)
                    {
                        if (target_mode == Mode::Visual_Line)
                            window_.ApplyMotion(buffer_, Motion::Down, selection_size - 1);
                        else
                            window_.ApplyMotion(buffer_, Motion::Right, selection_size - 1);
                    }
                    Largely_Reset();
                    return;
                }
                mode_ = target_mode;
                normal_parser_.SetMode(mode_);
                if (target_mode == Mode::Visual || target_mode == Mode::Visual_Line)
                    window_.SetAnchor(window_.GetCursor());
                Largely_Reset();
                return;
            }
            case ActionKind::Search:
                if (editoraction_.into_mode_ == Mode::CommandLine)
                {
                    if (*editoraction_.motion_ == Motion::Left_allow_crossline)
                        commandline_mode_ = "?";
                    if (*editoraction_.motion_ == Motion::Right_allow_crossline)
                        commandline_mode_ = "/";
                    command_ = "";
                    command_cursor = 0;
                    message_ = "";
                    search_count_ = editoraction_.count_.value_or(1);
                    mode_ = Mode::CommandLine;
                    Largely_Reset();
                    return;
                }
                else
                {
                    if (!last_search_motion.has_value())
                    {
                        message_ = "Error:No searching history.";
                        Largely_Reset();
                        return;
                    }
                    if ((*editoraction_.motion_ == Motion::Up) ^ (*last_search_motion == Motion::Left_allow_crossline))
                        window_.ApplySearch(buffer_, Motion::Right_allow_crossline, last_search_string, count);
                    else
                        window_.ApplySearch(buffer_, Motion::Left_allow_crossline, last_search_string, count);
                    Largely_Reset();
                }
                return;
            case ActionKind::Adjust:
                if (editoraction_.type_.has_value() && editoraction_.motion_.has_value())
                {
                    window_.AdjustViewport(buffer_, *editoraction_.motion_, *editoraction_.type_, count, editoraction_.count_.has_value());
                    Largely_Reset();
                    return;
                }
                return;
            }
        }
        catch (const std::runtime_error &e)
        {
            Largely_Reset();
            message_ = e.what();
            return;
        }
        Largely_Reset();
    }

    void Editor::Execute_withArgument(KeyEvent key)
    {
        Position now_cursor = window_.GetCursor();
        if (key.code_ == KeyCode::Delete || key.code_ == KeyCode::Backspace)
        {
            window_.Renew_Lastparser();
            Need_Arguments_ = false;
            editoraction_.kind_ = ActionKind::None;
            return;
        }
        switch (editoraction_.kind_)
        {
        case ActionKind::Replace:
        {
            const Position cursor_pos = window_.GetCursor();
            // 只接受可打印 ASCII 或 Tab; 其它按键(含 Esc/CR/控制键)取消整个命令
            if (key.code_ != KeyCode::Character || !(IsPrintable(key.value_) || key.value_ == '\t'))
            {
                Need_Arguments_ = false;
                Largely_Reset();
                return;
            }
            CapturePreEditBuffer();
            if (mode_ == Mode::Normal)
            {
                size_t count = editoraction_.count_.value_or(1);
                if (count == 0)
                    count = 1;
                const std::string &line = buffer_.GetLineAt(cursor_pos.row_);
                if (line.empty() || line.size() < cursor_pos.column_ + count)
                {
                    has_pre_edit_capture_ = false;
                    Need_Arguments_ = false;
                    Largely_Reset();
                    return;
                }
                for (size_t i = 0; i < count; i++)
                    buffer_.ReplaceCharacter(cursor_pos.row_, cursor_pos.column_ + i, key.value_);
                Position target{cursor_pos.row_, cursor_pos.column_ + count - 1};
                window_.SetCursor(buffer_, target, false);
                window_.SetCurswant(buffer_.GetLineAt(target.row_), target.column_);
                DealUndoList(now_cursor, true);
                Need_Arguments_ = false;
                mode_ = Mode::Normal;
                Largely_Reset();
                return;
            }
            Position restore_pos = now_cursor;
            if (mode_ == Mode::Visual)
            {
                const Position &anchor_pos = window_.GetAnchor();
                if (anchor_pos == cursor_pos)
                {
                    has_pre_edit_capture_ = false;
                    return;
                }
                restore_pos = anchor_pos < cursor_pos ? anchor_pos : cursor_pos;
                if (anchor_pos < cursor_pos)
                    window_.ApplyReplace(buffer_, key.value_, anchor_pos, {cursor_pos.row_, cursor_pos.column_ + 1});
                else
                    window_.ApplyReplace(buffer_, key.value_, cursor_pos, {anchor_pos.row_, anchor_pos.column_ + 1});
            }
            else if (mode_ == Mode::Visual_Line)
            {
                const Position &anchor_pos = window_.GetAnchor();
                size_t row_a = cursor_pos.row_, row_b = anchor_pos.row_;
                if (row_a > row_b)
                    std::swap(row_a, row_b);
                restore_pos = {row_a, 0};
                window_.ApplyReplace(buffer_, key.value_, {row_a, 0}, {row_b, buffer_.GetLineAt(row_b).size()});
            }
            window_.EnsureCursorVisible(buffer_);
            Need_Arguments_ = false;
            mode_ = Mode::Normal;
            Largely_Reset();
            DealUndoList(restore_pos);
            return;
        }
        case ActionKind::Mark:
        {
            Need_Arguments_ = false;
            if (key.code_ != KeyCode::Character)
            {
                message_ = "Error:Wrong mark!";
                Largely_Reset();
                return;
            }
            if (!editoraction_.type_.has_value())
            {
                buffer_.mark_.NewMark(key.value_, window_.GetCursor());
                Largely_Reset();
                return;
            }
            try
            {
                switch (*editoraction_.type_)
                {
                case ActionType::To:
                    window_.SetCursorSmart(buffer_, buffer_.mark_.GetMarkPosition(key.value_), false);
                    break;
                }
            }
            catch (const std::runtime_error &e)
            {
                message_ = e.what();
            }
            Largely_Reset();
        }
        case ActionKind::Waiting_Argument:
            if (key.code_ != KeyCode::Character)
            {
                Largely_Reset();
                Need_Arguments_ = false;
                return;
            }
            editoraction_.argument_name_ = key.value_;
            editoraction_.kind_ = ActionKind::None;
            Need_Arguments_ = false;
            return;

        case ActionKind::Recording:
            Largely_Reset();
            Need_Arguments_ = false;
            if (key.code_ != KeyCode::Character || key.value_ < 'a' || key.value_ > 'z')
                return;
            recording_name = key.value_;
            recording_register_.ClearRecord();
            return;
        case ActionKind::Play:
        {
            const bool is_q = editoraction_.argument_name_ == '@';
            size_t times = 1;
            if (editoraction_.count_.has_value() && *editoraction_.count_ > 0)
                times = *editoraction_.count_;
            Largely_Reset();
            Need_Arguments_ = false;
            if (key.code_ != KeyCode::Character)
                return;
            std::optional<char> target;
            if (is_q)
            {
                if (!last_recorded_name.has_value())
                    return;
                target = *last_recorded_name;
            }
            else if (key.value_ == '@')
            {
                if (!last_playing_name.has_value())
                    return;
                target = *last_playing_name;
            }
            else
            {
                if (key.value_ < 'a' || key.value_ > 'z')
                    return;
                target = key.value_;
            }
            auto it = register_.find(*target);
            if (it == register_.end())
                return;
            std::vector<KeyEvent> keys = it->second.GetPlaybackKeys();
            if (keys.empty())
                return;
            if (playback_stack_.empty())
            {
                macro_has_effective_ = false;
                macro_restore_pos_ = {0, 0};
            }
            PlaybackFrame frame;
            frame.keys = std::move(keys);
            frame.remaining = times;
            playback_stack_.push_back(std::move(frame));
            last_playing_name = target;
            return;
        }
        }
    }

    // Insert模式下Editor对于KeyEvent的处理.
    void Editor::HandleInsert(KeyEvent key)
    {
        // 在该函数中你需要同时照顾Buffer和Window的状态
        // 1. 若是Escape退出插入模式
        // 2. Enter在光标处分行,光标移动到新行开头
        // 3. Backspace删除前一个字符;若在行首且不是第一行,则与上一行合并
        // 4. 可打印字符和Tab插入当前位置,光标向后移动一列
        // 修改内容后记得同步Window中的光标,插入模式允许光标位于line.size()
        Position cursor_position = window_.GetCursor();
        switch (key.code_)
        {
        case KeyCode::Escape:
            LeaveInsert();
            break;
        case KeyCode::Enter:
            buffer_.SplitLine(cursor_position.row_, cursor_position.column_);
            window_.ApplyMotion(buffer_, Motion::Go_Down_Line, 1);
            insert_effective_ = true;
            if (editoraction_.count_.has_value())
                Insert_Keys_.push_back(key);
            // window_.SetCursor(buffer_, window_.GetCursor(), true);
            break;
        case KeyCode::Backspace:
            if (cursor_position.column_ == 0)
            {
                if (cursor_position.row_ != 0)
                {
                    window_.ApplyMotion(buffer_, Motion::Go_Up_Line, 1);
                    buffer_.JoinLine(window_.GetCursor().row_);
                    insert_effective_ = true;
                }
            }
            else
            {
                buffer_.EraseCharacter(cursor_position.row_, cursor_position.column_);
                window_.ApplyMotion(buffer_, Motion::Left, 1);
                insert_effective_ = true;
            }
            // window_.SetCursor(buffer_, window_.GetCursor(), true);
            if (editoraction_.count_.has_value())
            {
                if (Insert_Keys_.size() > 0 && Insert_Keys_[Insert_Keys_.size() - 1].code_ != KeyCode::Backspace)
                    Insert_Keys_.pop_back();
                else
                    Insert_Keys_.push_back(key);
            }
            break;
        case KeyCode::Delete:
            if (cursor_position.column_ + 1 <= buffer_.GetLineAt(cursor_position.row_).size())
            {
                buffer_.EraseCharacter(cursor_position.row_, cursor_position.column_ + 1);
                insert_effective_ = true;
            }
            else if (cursor_position.column_ == buffer_.GetLineAt(cursor_position.row_).size() && cursor_position.row_ + 1 < buffer_.GetLineCount())
            {
                buffer_.JoinLine(cursor_position.row_);
                insert_effective_ = true;
            }
            if (editoraction_.count_.has_value())
                Insert_Keys_.push_back(key);
            break;
        case KeyCode::Character:
            buffer_.InsertCharacter(cursor_position.row_, cursor_position.column_, key.value_);
            window_.ApplyMotion(buffer_, Motion::Right, 1);
            insert_effective_ = true;
            if (editoraction_.count_.has_value())
                Insert_Keys_.push_back(key);
            // window_.SetCursor(buffer_, window_.GetCursor(), true);
            break;
        case KeyCode::ArrowLeft:
            window_.ApplyMotion(buffer_, Motion::Left, 1);
            editoraction_ = {}; // 移动了，就不管count了
            break;
        case KeyCode::ArrowRight:
            window_.ApplyMotion(buffer_, Motion::Right, 1);
            editoraction_ = {};
            break;
        case KeyCode::ArrowUp:
            window_.ApplyMotion(buffer_, Motion::Up, 1);
            editoraction_ = {};
            break;
        case KeyCode::ArrowDown:
            window_.ApplyMotion(buffer_, Motion::Down, 1);
            editoraction_ = {};
            break;
        }
        return;
        // throw std::runtime_error("Not implemented.");
    }
    void Editor::EnterInsert(Position position)
    {
        // 切换到Insert模式,设置插入位置并清除旧提示;允许光标停在行尾字符之后(清除旧提示还未完成)
        message_ = "";
        command_ = "";
        window_.Renew_Lastparser();
        window_.SetCursor(buffer_, window_.GetCursor(), true);
        mode_ = Mode::Insert;
        last_cursor_ = window_.GetCursor();
        insert_effective_ = false;
        insert_restore_custom_ = false;
        return;
    }

    void Editor::LeaveInsert()
    {
        // 从插入位置回到Normal模式的字符位置:不在行首时先左移一列,再限制光标范围
        if (editoraction_.count_.has_value() && *editoraction_.count_ > 1)
        {
            size_t expect_count = *editoraction_.count_;
            bool insert_above = editoraction_.kind_ == ActionKind::InsertBefore &&
                                editoraction_.motion_ == Motion::Up;
            editoraction_ = {};
            if (insert_above)
            {
                for (size_t repetition = 1; repetition < expect_count; repetition++)
                {
                    size_t row = window_.GetCursor().row_;
                    buffer_.SplitLine(row, buffer_.GetLineAt(row).size());
                    window_.SetCursor(buffer_, {row + 1, 0}, true);
                    for (size_t index = 0; index < Insert_Keys_.size(); index++)
                        HandleInsert(Insert_Keys_[index]);
                }
            }
            else if (Insert_Keys_.size() > 0)
            {
                size_t count = 1;
                while (count < expect_count)
                {
                    for (size_t index = 0; index < Insert_Keys_.size(); index++)
                        HandleInsert(Insert_Keys_[index]);
                    count++;
                }
            }
        }
        Insert_Keys_.clear();
        window_.ApplyMotion(buffer_, Motion::Left, 1);
        window_.SetCursor(buffer_, window_.GetCursor(), false);
        Position restore_pos = insert_restore_custom_ ? insert_restore_pos_ : last_cursor_;
        if (insert_effective_)
            DealUndoList(restore_pos, true);
        else
            DealUndoList(restore_pos);
        insert_effective_ = false;
        insert_restore_custom_ = false;
        mode_ = Mode::Normal;
        Largely_Reset();
        return;
    }

    void Editor::HandleCommandLine(KeyEvent key) // 主要完成输入
    {
        // 命令内容保存在command_中,不修改Buffer
        // Escape取消命令,Enter执行命令,Backspace删除末尾字符,可打印字符追加到末尾
        // 注意空命令不能再删除字符
        const bool is_search = commandline_mode_[0] == '/' || commandline_mode_[0] == '?';
        switch (key.code_)
        {
        case KeyCode::Escape:
            LeaveCommandLine();
            return;
        case KeyCode::Enter:
            if (commandline_mode_[0] == ':')
            {
                ExecuteCommandLine();
            }
            else if (is_search)
            {
                const bool forward = commandline_mode_[0] == '/';
                const Motion direction = forward ? Motion::Right_allow_crossline : Motion::Left_allow_crossline;
                if (!command_.empty() || !last_search_string.empty())
                {
                    if (!command_.empty())
                        last_search_string = command_;
                    last_search_motion = direction;
                    try
                    {
                        window_.ApplySearch(buffer_, direction, last_search_string, search_count_);
                    }
                    catch (const std::runtime_error &e)
                    {
                        message_ = e.what();
                    }
                }
            }
            LeaveCommandLine();
            return;
        case KeyCode::Backspace:
            if (is_search)
            {
                if (!command_.empty())
                {
                    command_.pop_back();
                    command_cursor = command_.size();
                }
                break;
            }
            if (command_cursor != 0)
            {
                command_.erase(command_.begin() + command_cursor - 1);
                command_cursor -= 1;
            }
            else if (command_.empty())
            {
                LeaveCommandLine();
                return;
            }
            break;
        case KeyCode::Delete:
            if (is_search)
                break;
            if (command_cursor != 0)
            {
                command_.erase(command_.begin() + command_cursor - 1);
                command_cursor -= 1;
            }
            else if (command_.empty())
            {
                LeaveCommandLine();
                return;
            }
            break;
        case KeyCode::Character:
            if (is_search && !IsPrintable(key.value_))
                break;
            command_.insert(command_.begin() + command_cursor, key.value_);
            command_cursor++;
            break;
        case KeyCode::ArrowLeft:
            if (is_search)
                break;
            if (command_cursor != 0)
                command_cursor--;
            break;
        case KeyCode::ArrowRight:
            if (is_search)
                break;
            if (command_cursor != command_.size())
                command_cursor++;
            break;
        default:
            break;
        }
    }

    void Editor::ExecuteCommandLine()
    {
        // 1. 保存去掉首尾空白后的命令(用trim),再退出命令行模式,因为退出会清空command_
        // 2. 空命令直接返回,否则按第一个空格或Tab拆成命令名和参数
        // 3. 在Basic部分中你会发现最后命令就一个命令名,直接根据要求的命令名执行
        // 4. 无法识别的命令写入message_,供下一次刷新显示
        std::string trim_command = Trim(command_);
        if (trim_command.empty())
        {
            return;
        }
        size_t index_firstspace = 0;
        while (index_firstspace < trim_command.size() && trim_command[index_firstspace] != ' ' && trim_command[index_firstspace] != '\t')
        {
            index_firstspace++;
        }
        std::string argument = ""; // 参数
        bool force_target = false; // 记录感叹号
        if (index_firstspace < trim_command.size())
        {
            argument = trim_command.substr(index_firstspace);
            argument = Trim(argument);
            trim_command = trim_command.substr(0, index_firstspace);
        }
        if (trim_command[trim_command.size() - 1] == '!')
        {
            force_target = true;
            trim_command = trim_command.substr(0, trim_command.size() - 1);
        }
        std::vector<std::string> arguments;
        for (size_t position = 0; position < argument.size();)
        {
            while (position < argument.size() && std::isspace(static_cast<unsigned char>(argument[position])))
                position++;
            if (position >= argument.size())
                break;
            size_t start = position;
            while (position < argument.size() && !std::isspace(static_cast<unsigned char>(argument[position])))
                position++;
            arguments.push_back(argument.substr(start, position - start));
        }

        bool is_quit = IsCommandAbbreviation(trim_command, "quit");
        bool is_write = IsCommandAbbreviation(trim_command, "write");
        bool is_wq = trim_command == "wq";
        bool is_edit = IsCommandAbbreviation(trim_command, "edit");
        if (is_quit) // 处理quit
        {
            if (!arguments.empty())
            {
                message_ = "Error:Wrong Command!";
                return;
            }
            if (!force_target && IsModified())
            {
                message_ = "WARNING:No save since last change.";
                return;
            }
            running_ = false;
            return;
        }
        else if (is_write || is_wq) // 处理write
        {
            if (arguments.size() > 1)
            {
                message_ = "Error:Wrong Command!";
                return;
            }
            std::string file = arguments.empty() ? "" : arguments[0];
            if (SaveBuffer((std::filesystem::path)file) && is_wq)
            {
                running_ = false;
                return;
            }
        }
        else if (is_edit)
        {
            if (arguments.size() > 1)
            {
                message_ = "Error:Wrong Command!";
                return;
            }
            if (arguments.empty() && !buffer_.HasFileName())
            {
                message_ = "Error:No File Name.";
                return;
            }
            if (!force_target && IsModified())
            {
                message_ = "WARNING:No save since last change.";
                return;
            }
            std::string file = arguments.empty() ? "" : arguments[0];
            buffer_.mark_.Clear();
            buffer_.EditFile(std::filesystem::path(file));
            window_.SetCursor(buffer_,{0,0},false);
            window_.EnsureCursorVisible(buffer_);
            undo_list.clear();
            undo_position_ = 0;
            saved_node_ = 0;
            has_pre_edit_capture_ = false;
            DealUndoList();
        }
        else
        {
            message_ = "Error:Wrong Command!";
            return;
        }
        return;
    }

    void Editor::LeaveCommandLine()
    {
        // 恢复Normal模式并清空正在输入的命令
        command_ = "";
        command_cursor = 0;
        search_count_ = 1;
        mode_ = Mode::Normal;
    }

    void Editor::RememberVisualSelection()
    {
        if (mode_ != Mode::Visual && mode_ != Mode::Visual_Line)
            return;
        Position anchor_pos = window_.GetAnchor();
        Position cursor_pos = window_.GetCursor();
        last_visual_mode_ = mode_;
        if (mode_ == Mode::Visual_Line)
        {
            size_t first_row = std::min(anchor_pos.row_, cursor_pos.row_);
            size_t last_row = std::max(anchor_pos.row_, cursor_pos.row_);
            last_visual_size_ = last_row - first_row + 1;
        }
        else
        {
            Position start = anchor_pos < cursor_pos ? anchor_pos : cursor_pos;
            Position end = anchor_pos < cursor_pos ? cursor_pos : anchor_pos;
            size_t characters = 0;
            if (start.row_ == end.row_)
            {
                characters = end.column_ - start.column_ + 1;
            }
            else
            {
                if (start.row_ < buffer_.GetLineCount())
                    characters += buffer_.GetLineAt(start.row_).size() - start.column_ + 1;
                for (size_t row = start.row_ + 1; row < end.row_ && row < buffer_.GetLineCount(); row++)
                    characters += buffer_.GetLineAt(row).size() + 1;
                if (end.row_ < buffer_.GetLineCount())
                    characters += end.column_ + 1;
            }
            last_visual_size_ = characters == 0 ? 1 : characters;
        }
        last_visual_valid_ = true;
    }

    void Editor::HandleVisual(KeyEvent key) // 处理Visual模式
    {
        EditorAction action = normal_parser_.Feed(key);
        if (action.kind_ == ActionKind::None)
        {
            if (!normal_parser_.Pending())
                window_.Renew_Lastparser();
            return;
        }
        editoraction_ = action;
        if (editoraction_.kind_ == ActionKind::Undefined)
        {
            Largely_Reset();
            return;
        }
        size_t count{1}, index{1};
        bool Modified = false;
        Position now_cursor = window_.GetCursor();
        const Position cursor_pos{window_.GetCursor()}, anchor_pos{window_.GetAnchor()};
        Position selection_start;
        if (mode_ == Mode::Visual)
            selection_start = anchor_pos < cursor_pos ? anchor_pos : cursor_pos;
        else
            selection_start = {std::min(anchor_pos.row_, cursor_pos.row_), 0};
        if (editoraction_.count_.has_value())
            count = *editoraction_.count_;

        switch (editoraction_.kind_)
        {
        case ActionKind::Delete:
        case ActionKind::Paste:
        case ActionKind::MergeLine:
        case ActionKind::Shift:
        case ActionKind::Indent:
        case ActionKind::Unindent:
        case ActionKind::InsertBefore:
        case ActionKind::InsertAfter:
            CapturePreEditBuffer();
            break;
        default:
            has_pre_edit_capture_ = false;
            break;
        }

        // 根据Action的种类调用对应模块
        try
        {
            switch (editoraction_.kind_)
            {
            case ActionKind::None:
                return;
            case ActionKind::Waiting_Argument:
                Need_Arguments_ = true; // 需要参数
                return;
            case ActionKind::Move:
                // 交给Window吧，move即可
                if (!editoraction_.type_.has_value()) // 防止一些意外情况
                {
                    Largely_Reset();
                    message_ = "ERROR:UNKNOWN-Move (with no type).";
                    return;
                }
                switch (*editoraction_.type_)
                {
                case ActionType::Ordinary:
                    window_.ApplyMotion(buffer_, *editoraction_.motion_, count);
                    break;
                case ActionType::word:
                case ActionType::WORD:
                    window_.ApplyMoveword(buffer_, *editoraction_.motion_, *editoraction_.type_ == ActionType::WORD, count);
                    break;
                case ActionType::Match:
                    Position match_pos = window_.Parenthesis_Matching(buffer_);
                    if (match_pos.row_ < buffer_.GetLineCount())
                        window_.SetCursor(buffer_, match_pos, true);
                    else
                        message_ = "Error:Patterns could not be found";
                    break;
                }
                window_.SetCursor(buffer_, window_.GetCursor(), true);
                Largely_Reset();
                return;
            case ActionKind::Undo:
            case ActionKind::Redo: // 导致退出VisualMode
                mode_ = Mode::Normal;
                return;
            case ActionKind::Replace:
                Need_Arguments_ = true; // 我们需要参数，所以这次处理不掉
                return;
            case ActionKind::Delete:
                RememberVisualSelection();
                register_[editoraction_.argument_name_] = Register();
                if (mode_ == Mode::Visual)
                {
                    if (anchor_pos < cursor_pos)
                    {
                        register_[editoraction_.argument_name_].Copy_into_Reg(buffer_, anchor_pos, {cursor_pos.row_, cursor_pos.column_ + 1});
                        buffer_.EraseCharacters(anchor_pos.row_, anchor_pos.column_, cursor_pos.row_, cursor_pos.column_ + 1);
                        window_.SetCursor(buffer_, anchor_pos, true);
                    }
                    else
                    {
                        register_[editoraction_.argument_name_].Copy_into_Reg(buffer_, cursor_pos, {anchor_pos.row_, anchor_pos.column_ + 1});
                        buffer_.EraseCharacters(cursor_pos.row_, cursor_pos.column_, anchor_pos.row_, anchor_pos.column_ + 1);
                        window_.SetCursor(buffer_, cursor_pos, true);
                    }
                }
                else if (mode_ == Mode::Visual_Line)
                {
                    size_t first_row = std::min(anchor_pos.row_, cursor_pos.row_);
                    size_t last_row = std::max(anchor_pos.row_, cursor_pos.row_);
                    register_[editoraction_.argument_name_].Copy_into_Reg(buffer_, first_row, last_row + 1);
                    bool all_lines = first_row == 0 && last_row + 1 == buffer_.GetLineCount();
                    buffer_.EraseLines(first_row, last_row + 1);
                    if (editoraction_.into_mode_ == Mode::Insert)
                    {
                        // Visual line change: keep an empty line at the first affected row.
                        if (!all_lines)
                            buffer_.InsertLines(first_row, {""});
                        window_.SetCursor(buffer_, {first_row, 0}, true);
                    }
                    else
                    {
                        // Visual line delete: cursor stays on the first affected row,
                        // keeping the starting column (clamped by the new line).
                        window_.SetCursor(buffer_, {first_row, anchor_pos.column_}, true);
                    }
                }
                window_.SetCursor(buffer_, window_.GetCursor(), editoraction_.into_mode_ == Mode::Insert);
                window_.EnsureCursorVisible(buffer_);
                if (editoraction_.into_mode_ != Mode::Insert)
                    window_.SetCurswant(buffer_.GetLineAt(window_.GetCursor().row_), window_.GetCursor().column_);
                mode_ = Mode::Normal;
                if (editoraction_.into_mode_ == Mode::Insert) // change
                {
                    EnterInsert(window_.GetCursor());
                    insert_restore_pos_ = selection_start;
                    insert_restore_custom_ = true;
                }
                else
                {
                    DealUndoList(selection_start);
                }
                Largely_Reset();
                return;
            case ActionKind::Jump_To: // 确定3个参数 1.往什么方向跳跃 2.跳多少(缺省为1) 3.跳跃规则
                if (editoraction_.motion_.has_value() && editoraction_.type_.has_value())
                {
                    window_.ApplyJumpto(buffer_, *editoraction_.motion_, *editoraction_.type_, count);
                    window_.EnsureCursorVisible(buffer_);
                    Largely_Reset();
                }
                return;
            case ActionKind::Indent:
            case ActionKind::Unindent:
            {
                RememberVisualSelection();
                size_t first_row = std::min(cursor_pos.row_, anchor_pos.row_);
                size_t last_row = std::max(cursor_pos.row_, anchor_pos.row_);
                window_.ApplyIndentRange(buffer_, first_row, last_row, editoraction_.kind_ == ActionKind::Indent);
                window_.SetCursor(buffer_, window_.GetCursor(), false);
                window_.EnsureCursorVisible(buffer_);
                DealUndoList({first_row, 0});
                mode_ = Mode::Normal;
                Largely_Reset();
                return;
            }
            case ActionKind::Copy:
            {
                RememberVisualSelection();
                register_[editoraction_.argument_name_] = Register();
                Position copy_cursor = selection_start;
                if (mode_ == Mode::Visual)
                {
                    Position start = anchor_pos < cursor_pos ? anchor_pos : cursor_pos;
                    Position end = anchor_pos < cursor_pos ? cursor_pos : anchor_pos;
                    register_[editoraction_.argument_name_].Copy_into_Reg(buffer_, start, {end.row_, end.column_ + 1});
                }
                else if (mode_ == Mode::Visual_Line)
                {
                    size_t first_row = std::min(anchor_pos.row_, cursor_pos.row_);
                    size_t last_row = std::max(anchor_pos.row_, cursor_pos.row_);
                    register_[editoraction_.argument_name_].Copy_into_Reg(buffer_, first_row, last_row + 1);
                    copy_cursor = {first_row, 0};
                }
                window_.SetCursor(buffer_, copy_cursor, false);
                window_.SetCurswant(buffer_.GetLineAt(window_.GetCursor().row_), window_.GetCursor().column_);
                mode_ = Mode::Normal;
                return;
            }
            case ActionKind::Paste:
                if (editoraction_.motion_.has_value() && editoraction_.type_.has_value())
                {
                    if (register_.find(editoraction_.argument_name_) != register_.end())
                    {
                        register_[editoraction_.argument_name_].Execute_paste(buffer_, window_, editoraction_);
                        window_.EnsureCursorVisible(buffer_);
                        DealUndoList(selection_start);
                    }
                    else
                    {
                        message_ = "Error:Nothing in register " + std::string(1, editoraction_.argument_name_);
                    }
                    Largely_Reset();
                }
                return;
            case ActionKind::Recording:
                if (recording_name.has_value())
                {
                    recording_register_.Remove_back();
                    register_[*recording_name].addRegister(std::move(recording_register_));
                    last_recorded_name = recording_name;
                    recording_name = std::nullopt;
                    Largely_Reset();
                }
                else
                {
                    Need_Arguments_ = true;
                    return;
                }
                break;
            case ActionKind::Play:
                if (editoraction_.argument_name_ == '@')
                {
                    Execute_withArgument({KeyCode::Character, '@'});
                    return;
                }
                else
                {
                    Need_Arguments_ = true;
                    return;
                }
            case ActionKind::Mark:
                Need_Arguments_ = true; // 我们需要参数，所以这次处理不掉
                return;
            case ActionKind::Shift:
                RememberVisualSelection();
                if (mode_ == Mode::Visual)
                {
                    if (anchor_pos < cursor_pos)
                    {
                        for (size_t row = anchor_pos.row_; row <= cursor_pos.row_ && row < buffer_.GetLineCount(); row++)
                        {
                            for (size_t column = 0; column < buffer_.GetLineAt(row).size(); column++)
                            {
                                if ((Position){row, column} < anchor_pos || cursor_pos < (Position){row, column})
                                    continue;
                                buffer_.ReplaceCharacter(row, column, Assist::ShiftLetterCase(buffer_.GetLineAt(row)[column]));
                            }
                        }
                    }
                    else
                    {
                        for (size_t row = cursor_pos.row_; row <= anchor_pos.row_ && row < buffer_.GetLineCount(); row++)
                        {
                            for (size_t column = 0; column < buffer_.GetLineAt(row).size(); column++)
                            {
                                if (anchor_pos < (Position){row, column} || (Position){row, column} < cursor_pos)
                                    continue;
                                buffer_.ReplaceCharacter(row, column, Assist::ShiftLetterCase(buffer_.GetLineAt(row)[column]));
                            }
                        }
                    }
                }
                if (mode_ == Mode::Visual_Line)
                {
                    for (size_t row = std::min(cursor_pos.row_, anchor_pos.row_); row <= std::max(cursor_pos.row_, anchor_pos.row_) && row < buffer_.GetLineCount(); row++)
                    {
                        for (size_t column = 0; column < buffer_.GetLineAt(row).size(); column++)
                        {
                            buffer_.ReplaceCharacter(row, column, Assist::ShiftLetterCase(buffer_.GetLineAt(row)[column]));
                        }
                    }
                }
                window_.SetCursor(buffer_, selection_start, false);
                window_.SetCurswant(buffer_.GetLineAt(window_.GetCursor().row_), window_.GetCursor().column_);
                window_.EnsureCursorVisible(buffer_);
                DealUndoList(selection_start);
                mode_ = Mode::Normal;
                Largely_Reset();
                return;
            case ActionKind::MergeLine: // 处理J
                for (index = 1; index <= count; index++)
                {
                    if (window_.GetCursor().row_ + 1 < buffer_.GetLineCount())
                    {
                        std::string_view s_line = buffer_.GetLineAt(window_.GetCursor().row_);
                        if (s_line.size() > 0 && s_line[s_line.size() - 1] != ' ')
                        {
                            buffer_.InsertCharacter(window_.GetCursor().row_, s_line.size(), ' ');
                            s_line = buffer_.GetLineAt(window_.GetCursor().row_ + 1);
                            index = 0;
                            while (index < s_line.size() && (s_line[index] == ' ' || s_line[index] == '\t'))
                            {
                                index++;
                                buffer_.EraseCharacter(window_.GetCursor().row_ + 1, index);
                            }
                            buffer_.JoinLine(window_.GetCursor().row_);
                            window_.SetCursor(buffer_, window_.GetCursor(), false);
                        }
                        Modified = true;
                    }
                    else
                        break;
                }
                Largely_Reset();
                if (Modified)
                    DealUndoList(selection_start);
                mode_ = Mode::Normal;
                return;
            case ActionKind::InsertBefore:
                // 进入InsertMode,Editor自己就有对应方法
                Insert_Keys_.clear();
                if (editoraction_.motion_.has_value())
                {
                    switch (*editoraction_.motion_)
                    {
                    case Motion::Up:
                        buffer_.SplitLine(now_cursor.row_, 0);
                        window_.SetCursor(buffer_, {now_cursor.row_, 0}, true);
                        break;
                    case Motion::Goto_First_Noblank:
                        window_.ApplyMotion(buffer_, *editoraction_.motion_, 1);
                        break;
                    default:
                        break;
                    }
                }
                EnterInsert(window_.GetCursor());
                if (editoraction_.motion_ == Motion::Up)
                {
                    insert_restore_pos_ = now_cursor;
                    insert_restore_custom_ = true;
                }
                return;
            case ActionKind::InsertAfter:
                // 从当前Char之后进入InsertMode
                // 特判:如果Buffer表示当前Cursor所在的行是空的怎么办?
                Insert_Keys_.clear();
                if (editoraction_.motion_.has_value())
                {
                    switch (*editoraction_.motion_)
                    {
                    case Motion::Down:
                        buffer_.SplitLine(now_cursor.row_ + 1, 0);
                        window_.SetCursor(buffer_, {now_cursor.row_ + 1, 0}, true);
                        Insert_Keys_.push_back({KeyCode::Enter, '\r'});
                        break;
                    case Motion::Goto_Back:
                        window_.ApplyMotion(buffer_, *editoraction_.motion_, 1);
                        break;
                    case Motion::Right:
                        window_.ApplyMotion(buffer_, Motion::Right, 1);
                    default:
                        break;
                    }
                }
                window_.SetCursor(buffer_, window_.GetCursor(), true);
                EnterInsert(window_.GetCursor());
                if (editoraction_.motion_ == Motion::Down)
                {
                    insert_restore_pos_ = now_cursor;
                    insert_restore_custom_ = true;
                }
                return;
            case ActionKind::EnterCommandLine:
                // 进入Command Mode
                // 记得清空当前的message之类的遗留状态
                message_ = "";
                command_ = "";
                commandline_mode_ = ":";
                mode_ = Mode::CommandLine;
                normal_parser_.Reset();
                editoraction_ = {};
                return;
            case ActionKind::ShiftMode:
                message_ = "";
                mode_ = editoraction_.into_mode_;
                normal_parser_.SetMode(mode_);
                Largely_Reset();
                return;
            case ActionKind::Adjust:
                if (editoraction_.type_.has_value() && editoraction_.motion_.has_value())
                {
                    window_.AdjustViewport(buffer_, *editoraction_.motion_, *editoraction_.type_, count, editoraction_.count_.has_value());
                    Largely_Reset();
                    return;
                }
                return;
            }
        }
        catch (const std::runtime_error &e)
        {
            Largely_Reset();
            message_ = e.what();
            return;
        }
        Largely_Reset();
    }

    bool Editor::IsModified() const
    {
        if (!undo_list.empty() && undo_position_ > 0)
        {
            size_t current_node = undo_position_ - 1;
            if (!saved_node_.has_value() || *saved_node_ != current_node)
                return true;
        }
        return buffer_.IsModified();
    }

    bool Editor::SaveBuffer(const std::filesystem::path &path)
    {
        // 1. path为空时调用Save,否则调用SaveAs
        // 2. 捕获保存时的异常,把错误写入message_并返回false
        // 3. 成功后生成包含文件名和行数的提示,返回true,供wq判断是否可以退出
        try
        {
            if (!IsModified() && !(buffer_.GetLineCount() == 1 && buffer_.GetLineAt(0) == ""))
            {
                if ((buffer_.Same_path(path)))
                {
                    message_ = "No thing renewed.";
                    return true;
                }
                buffer_.NoExNewlineSaveAs(path);
            }
            if (path.empty())
            {
                buffer_.Save();
            }
            else
            {
                buffer_.SaveAs(path);
            }
        }
        catch (const std::runtime_error &e)
        {
            message_ = e.what();
            return false;
        }
        saved_node_ = undo_position_ > 0 ? undo_position_ - 1 : 0;
        size_t total_lines = buffer_.GetLineCount();
        if (buffer_.GetLineAt(total_lines - 1) == "")
        {
            total_lines--;
        }
        message_ = "File Name:" + buffer_.GetDisplayName() + " total lines:" + std::to_string(total_lines);
        return true;
    }

} // namespace sjtu
