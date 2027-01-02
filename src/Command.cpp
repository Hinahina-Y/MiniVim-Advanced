#include "Command.hpp"

namespace sjtu
{
    namespace
    {
        bool IsDigit(KeyEvent key)
        {
            return key.code_ == KeyCode::Character && key.value_ >= '0' && key.value_ <= '9';
        }

        bool CharacterMotion(char value, Motion &motion, ActionType &type)
        {
            type = ActionType::Ordinary;
            switch (value)
            {
            case 'h':
                motion = Motion::Left;
                return true;
            case 'j':
                motion = Motion::Down;
                return true;
            case 'k':
                motion = Motion::Up;
                return true;
            case 'l':
                motion = Motion::Right;
                return true;
            case '0':
                motion = Motion::Goto_Front;
                return true;
            case '$':
                motion = Motion::Goto_Back;
                return true;
            case '^':
                motion = Motion::Goto_First_NonSpace;
                return true;
            case 'w':
                motion = Motion::Right;
                type = ActionType::word;
                return true;
            case 'e':
                motion = Motion::Down;
                type = ActionType::word;
                return true;
            case 'b':
                motion = Motion::Up;
                type = ActionType::word;
                return true;
            case 'W':
                motion = Motion::Right;
                type = ActionType::WORD;
                return true;
            case 'E':
                motion = Motion::Down;
                type = ActionType::WORD;
                return true;
            case 'B':
                motion = Motion::Up;
                type = ActionType::WORD;
                return true;
            default:
                return false;
            }
        }

        bool KeyMotion(KeyEvent key, Motion &motion, ActionType &type)
        {
            if (key.code_ == KeyCode::Character)
                return CharacterMotion(key.value_, motion, type);
            type = ActionType::Ordinary;
            switch (key.code_)
            {
            case KeyCode::ArrowLeft:
                motion = Motion::Left;
                return true;
            case KeyCode::ArrowRight:
                motion = Motion::Right;
                return true;
            case KeyCode::ArrowUp:
                motion = Motion::Up;
                return true;
            case KeyCode::ArrowDown:
                motion = Motion::Down;
                return true;
            case KeyCode::Backspace:
                motion = Motion::Left_allow_crossline;
                return true;
            default:
                return false;
            }
        }
    } // namespace

    EditorAction NormalModeParser::Feed(KeyEvent key)
    {
        if (key.code_ == KeyCode::Escape)
        {
            Reset();
            return {};
        }
        if (pending_prefix_ == PendingPrefix::Register)
        {
            if (key.code_ != KeyCode::Character)
            {
                Reset();
                return {};
            }
            register_name_ = key.value_;
            pending_prefix_ = PendingPrefix::None;
            return {};
        }
        if (pending_prefix_ == PendingPrefix::G)
            return FeedG(key);
        if (pending_prefix_ == PendingPrefix::Z)
            return FeedZ(key);
        if (IsDigit(key))
        {
            CountSlot &slot = operator_.has_value() ? operator_count_ : prefix_count_;
            if (slot.PushDigit(static_cast<size_t>(key.value_ - '0')))
                return {};
        }
        if (operator_.has_value())
            return FeedOperator(key);
        return FeedCommand(key);
    }

    EditorAction NormalModeParser::FeedCommand(KeyEvent key)
    {
        if (key.code_ == KeyCode::Character)
        {
            char value = key.value_;
            if (value == 'd' || value == 'c' || value == 'y' || value == '>' || value == '<')
            {
                if (InVisual())
                {
                    switch (value)
                    {
                    case 'd':
                        return Finish({ActionKind::Delete, std::nullopt, std::nullopt, std::nullopt, Mode::Normal}, PrefixCount());
                    case 'c':
                        return Finish({ActionKind::Delete, std::nullopt, std::nullopt, std::nullopt, Mode::Insert}, PrefixCount());
                    case 'y':
                        return Finish({ActionKind::Copy, std::nullopt, std::nullopt, std::nullopt, Mode::Normal}, PrefixCount());
                    case '>':
                        return Finish({ActionKind::Indent, std::nullopt, std::nullopt, std::nullopt, Mode::Normal}, PrefixCount());
                    case '<':
                        return Finish({ActionKind::Unindent, std::nullopt, std::nullopt, std::nullopt, Mode::Normal}, PrefixCount());
                    }
                }
                operator_ = value;
                operator_count_.Clear();
                return {};
            }
            if (value == 'g')
            {
                pending_prefix_ = PendingPrefix::G;
                return {};
            }
            if (value == 'z')
            {
                pending_prefix_ = PendingPrefix::Z;
                return {};
            }
            if (value == '"')
            {
                pending_prefix_ = PendingPrefix::Register;
                return {};
            }
            if (value == 'G')
            {
                if (prefix_count_.has_)
                    return Finish({ActionKind::Jump_To, Motion::Goto_First_Noblank, std::nullopt, ActionType::To}, PrefixCount());
                return Finish({ActionKind::Jump_To, Motion::Goto_First_Noblank, std::nullopt, ActionType::Max}, std::nullopt);
            }
            if (value == '%')
            {
                if (prefix_count_.has_)
                    return Finish({ActionKind::Jump_To, Motion::Down, std::nullopt, ActionType::To}, PrefixCount());
                return Finish({ActionKind::Move, Motion::Down, std::nullopt, ActionType::Match}, std::nullopt);
            }
            if (value == 'v' || value == 'V')
            {
                Mode target = value == 'v' ? Mode::Visual : Mode::Visual_Line;
                if (mode_ == Mode::Visual)
                    target = value == 'v' ? Mode::Normal : Mode::Visual_Line;
                else if (mode_ == Mode::Visual_Line)
                    target = value == 'v' ? Mode::Visual : Mode::Normal;
                return Finish({ActionKind::ShiftMode, std::nullopt, std::nullopt, std::nullopt, target}, PrefixCount());
            }

            Motion motion;
            ActionType type;
            if (CharacterMotion(value, motion, type))
                return Finish({ActionKind::Move, motion, std::nullopt, type}, PrefixCount());

            switch (value)
            {
            case 'i':
                return Finish({ActionKind::InsertBefore, Motion::Left, std::nullopt, std::nullopt, Mode::Insert}, PrefixCount());
            case 'I':
                return Finish({ActionKind::InsertBefore, Motion::Goto_First_Noblank, std::nullopt, std::nullopt, Mode::Insert}, PrefixCount());
            case 'a':
                return Finish({ActionKind::InsertAfter, Motion::Right, std::nullopt, std::nullopt, Mode::Insert}, PrefixCount());
            case 'A':
                return Finish({ActionKind::InsertAfter, Motion::Goto_Back, std::nullopt, std::nullopt, Mode::Insert}, PrefixCount());
            case 'o':
                return Finish({ActionKind::InsertAfter, Motion::Down, std::nullopt, std::nullopt, Mode::Insert}, PrefixCount());
            case 'O':
                return Finish({ActionKind::InsertBefore, Motion::Up, std::nullopt, std::nullopt, Mode::Insert}, PrefixCount());
            case ':':
                return Finish({ActionKind::EnterCommandLine, std::nullopt, std::nullopt, std::nullopt}, PrefixCount());
            case 'u':
                return Finish({ActionKind::Undo, std::nullopt, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'r' & 0x1FU:
                return Finish({ActionKind::Redo, std::nullopt, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'U':
                return Finish({ActionKind::Undo, std::nullopt, std::nullopt, ActionType::Line}, PrefixCount());
            case 'r':
                return Finish({ActionKind::Replace, std::nullopt, std::nullopt, std::nullopt}, PrefixCount());
            case 'x':
                return Finish({ActionKind::Delete, Motion::Right, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'X':
                return Finish({ActionKind::Delete, Motion::Left, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'D':
                return Finish({ActionKind::Delete, Motion::Goto_Back, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'C':
                return Finish({ActionKind::Delete, Motion::Goto_Back, std::nullopt, ActionType::Ordinary, Mode::Insert}, PrefixCount());
            case 'J':
                return Finish({ActionKind::MergeLine, std::nullopt, std::nullopt, std::nullopt}, PrefixCount());
            case 'm':
                return Finish({ActionKind::Mark, std::nullopt, std::nullopt, std::nullopt}, PrefixCount());
            case '`':
                return Finish({ActionKind::Mark, std::nullopt, std::nullopt, ActionType::To}, PrefixCount());
            case '~':
                return Finish({ActionKind::Shift, Motion::Right, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'Y':
                return Finish({ActionKind::Copy, Motion::Go_Copy, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'p':
                return Finish({ActionKind::Paste, Motion::Right, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'P':
                return Finish({ActionKind::Paste, Motion::Left, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'q':
                return Finish({ActionKind::Recording, std::nullopt, std::nullopt, std::nullopt}, PrefixCount());
            case '@':
                return Finish({ActionKind::Play, std::nullopt, std::nullopt, std::nullopt}, PrefixCount());
            case 'Q':
                return Finish({ActionKind::Play, std::nullopt, std::nullopt, std::nullopt, Mode::Normal, '@'}, PrefixCount());
            case '/':
                return Finish({ActionKind::Search, Motion::Right_allow_crossline, std::nullopt, ActionType::Ordinary, Mode::CommandLine}, RawPrefixCount());
            case '?':
                return Finish({ActionKind::Search, Motion::Left_allow_crossline, std::nullopt, ActionType::Ordinary, Mode::CommandLine}, RawPrefixCount());
            case 'n':
                return Finish({ActionKind::Search, Motion::Up, std::nullopt, ActionType::Ordinary}, RawPrefixCount());
            case 'N':
                return Finish({ActionKind::Search, Motion::Down, std::nullopt, ActionType::Ordinary}, RawPrefixCount());
            case 'E' & 0x1FU:
                return Finish({ActionKind::Adjust, Motion::Down, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'Y' & 0x1FU:
                return Finish({ActionKind::Adjust, Motion::Up, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'D' & 0x1FU:
                return Finish({ActionKind::Adjust, Motion::Go_Down_Line, std::nullopt, ActionType::Half}, PrefixCount());
            case 'U' & 0x1FU:
                return Finish({ActionKind::Adjust, Motion::Go_Up_Line, std::nullopt, ActionType::Half}, PrefixCount());
            case 'F' & 0x1FU:
                return Finish({ActionKind::Adjust, Motion::Go_Down_Line, std::nullopt, ActionType::Ordinary}, PrefixCount());
            case 'B' & 0x1FU:
                return Finish({ActionKind::Adjust, Motion::Go_Up_Line, std::nullopt, ActionType::Ordinary}, PrefixCount());
            default:
                break;
            }
        }
        if (key.code_ == KeyCode::Delete)
            return Finish({ActionKind::Delete, Motion::Right, std::nullopt, ActionType::Delete}, PrefixCount());
        Motion motion;
        ActionType type;
        if (KeyMotion(key, motion, type))
            return Finish({ActionKind::Move, motion, std::nullopt, type}, PrefixCount());
        Reset();
        return {};
    }

    EditorAction NormalModeParser::FeedOperator(KeyEvent key)
    {
        if (key.code_ == KeyCode::Character)
        {
            char value = key.value_;
            if (value == *operator_)
            {
                Motion motion = Motion::Go_Delete;
                if (*operator_ == 'y')
                    motion = Motion::Go_Copy;
                else if (*operator_ == '>' || *operator_ == '<')
                    motion = Motion::Go_Indent;
                return FinishOperator(motion, ActionType::Ordinary, MultiplyCounts(prefix_count_, operator_count_));
            }
            if (value == 'g')
            {
                pending_prefix_ = PendingPrefix::G;
                return {};
            }
            if (value == 'G')
            {
                bool explicit_count = prefix_count_.has_ || operator_count_.has_;
                std::optional<size_t> count = MultiplyCounts(prefix_count_, operator_count_);
                return FinishOperator(Motion::Goto_First_Noblank, explicit_count ? ActionType::To : ActionType::Max, count);
            }
            if (value == '%')
            {
                bool explicit_count = prefix_count_.has_ || operator_count_.has_;
                if (explicit_count)
                    return FinishOperator(Motion::Down, ActionType::To, MultiplyCounts(prefix_count_, operator_count_));
                return FinishOperator(Motion::Down, ActionType::Match, std::nullopt);
            }

            Motion motion;
            ActionType type;
            if (CharacterMotion(value, motion, type))
                return FinishOperator(motion, type, MultiplyCounts(prefix_count_, operator_count_));
            Reset();
            return {};
        }
        Motion motion;
        ActionType type;
        if (KeyMotion(key, motion, type))
            return FinishOperator(motion, type, MultiplyCounts(prefix_count_, operator_count_));
        Reset();
        return {};
    }

    EditorAction NormalModeParser::FeedG(KeyEvent key)
    {
        if (key.code_ != KeyCode::Character)
        {
            Reset();
            return {};
        }
        if (operator_.has_value())
        {
            std::optional<size_t> count = MultiplyCounts(prefix_count_, operator_count_);
            switch (key.value_)
            {
            case 'g':
                return FinishOperator(Motion::Goto_First_Noblank, ActionType::To, count);
            case 'e':
                return FinishOperator(Motion::Left, ActionType::word, count);
            case 'E':
                return FinishOperator(Motion::Left, ActionType::WORD, count);
            default:
                break;
            }
            Reset();
            return {};
        }
        switch (key.value_)
        {
        case 'g':
            return Finish({ActionKind::Jump_To, Motion::Goto_First_Noblank, std::nullopt, ActionType::To}, PrefixCount());
        case 'e':
            return Finish({ActionKind::Move, Motion::Left, std::nullopt, ActionType::word}, PrefixCount());
        case 'E':
            return Finish({ActionKind::Move, Motion::Left, std::nullopt, ActionType::WORD}, PrefixCount());
        default:
            break;
        }
        Reset();
        return {};
    }

    EditorAction NormalModeParser::FeedZ(KeyEvent key)
    {
        if (key.code_ != KeyCode::Character)
        {
            Reset();
            return {};
        }
        ActionType type;
        switch (key.value_)
        {
        case 't':
            type = ActionType::Max;
            break;
        case 'z':
            type = ActionType::Half;
            break;
        case 'b':
            type = ActionType::Min;
            break;
        default:
            Reset();
            return {};
        }
        return Finish({ActionKind::Adjust, Motion::Goto_First_Noblank, std::nullopt, type}, PrefixCount());
    }

    void NormalModeParser::Reset()
    {
        prefix_count_.Clear();
        operator_count_.Clear();
        operator_.reset();
        pending_prefix_ = PendingPrefix::None;
        register_name_.reset();
    }

    void NormalModeParser::SetMode(Mode mode)
    {
        if (mode_ == mode)
            return;
        mode_ = mode;
        Reset();
    }

    bool NormalModeParser::Pending() const
    {
        return prefix_count_.has_ || operator_count_.has_ || operator_.has_value() ||
               pending_prefix_ != PendingPrefix::None || register_name_.has_value();
    }

    std::optional<size_t> NormalModeParser::PrefixCount() const
    {
        if (!prefix_count_.has_)
            return std::nullopt;
        return prefix_count_.value_;
    }

    std::optional<size_t> NormalModeParser::RawPrefixCount() const
    {
        if (!prefix_count_.has_)
            return std::nullopt;
        return prefix_count_.raw_value_;
    }

    bool NormalModeParser::InVisual() const
    {
        return mode_ == Mode::Visual || mode_ == Mode::Visual_Line;
    }

    EditorAction NormalModeParser::Finish(EditorAction action, std::optional<size_t> count)
    {
        action.count_ = count;
        if (register_name_.has_value())
            action.argument_name_ = *register_name_;
        Reset();
        return action;
    }

    EditorAction NormalModeParser::FinishOperator(Motion motion, ActionType type, std::optional<size_t> count)
    {
        ActionKind kind = ActionKind::Delete;
        Mode into_mode = Mode::Normal;
        switch (*operator_)
        {
        case 'c':
            kind = ActionKind::Delete;
            into_mode = Mode::Insert;
            break;
        case 'y':
            kind = ActionKind::Copy;
            break;
        case '>':
            kind = ActionKind::Indent;
            break;
        case '<':
            kind = ActionKind::Unindent;
            break;
        default:
            kind = ActionKind::Delete;
            break;
        }
        return Finish({kind, motion, std::nullopt, type, into_mode}, count);
    }

} // namespace sjtu
