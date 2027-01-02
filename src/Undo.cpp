#include <cmath>

#include "Editor.hpp" //这是因为有些和撤回相关的操作需要editor实现，放在这里节约Editor.cpp大小

namespace sjtu
{
    void UnDo_ReDo::Renew_Time()
    {
        Timetag_ = time(nullptr);
    }

    void UnDo_ReDo::Renew_Position(Position pos)
    {
        pos_ = pos;
    }

    void UnDo_ReDo::SetRestorePosition(Position pos)
    {
        restore_pos_ = pos;
    }

    const Position &UnDo_ReDo::GetRestorePosition() const
    {
        return restore_pos_;
    }
    void UnDo_ReDo::Get_Do_Information(Buffer &buffer, Window &window)
    {
        size_t buffersize = buffer.GetLineCount();
        Undo_lines_.clear();
        for (size_t i = 0; i < buffersize; i++)
        {
            Undo_lines_.push_back(buffer.GetLineAt(i));
        }
        Renew_Position(window.GetCursor());
        Renew_Time();
        undo_mark_ = buffer.mark_;
    }
    const size_t UnDo_ReDo::GetUndoLineCount() const
    {
        return Undo_lines_.size();
    }
    const std::string &UnDo_ReDo::GetUndoLineAt(std::size_t row) const
    {
        return Undo_lines_[row];
    }
    const Position &UnDo_ReDo::GetUndoCursor() const
    {
        return pos_;
    }
    std::time_t UnDo_ReDo::GetTimeTag()
    {
        return Timetag_;
    }

    std::string UnDo_ReDo::GetUndoTime(std::time_t Previous_Timetag) const
    {
        size_t Seconds = 1 + (size_t)(std::fabs(std::difftime(Previous_Timetag, Timetag_)));
        if (Seconds > 600)
        {
            struct std::tm PreviousTime{};
            localtime_r(&Previous_Timetag, &PreviousTime);
            char s[64];
            std::strftime(s, sizeof(s), "%Y-%m-%d %H:%M:%S", &PreviousTime);
            return std::string(s);
        }
        std::string ReturnString = std::to_string(Seconds) + " second";
        if (Seconds > 2)
        {
            ReturnString += "s";
        }
        ReturnString += " ago";
        return ReturnString;
    }

    void UnDo_ReDo::ApplyUndo(Buffer &buffer, Window &window, Position restore)
    {
        buffer.copyBuffer(Undo_lines_);
        buffer.mark_ = undo_mark_;
        window.SetCursor(buffer, restore, false);
        window.EnsureCursorVisible(buffer);
        Position cursor = window.GetCursor();
        window.SetCurswant(buffer.GetLineAt(cursor.row_), cursor.column_);
        Renew_Time();
    }

    void Editor::DealUndoList(Position pos, bool force)
    {
        bool no_modified = false;
        if (!undo_list.empty())
        {
            no_modified = true;
            if (undo_list[undo_position_ - 1].GetUndoLineCount() != buffer_.GetLineCount())
            {
                no_modified = false;
            }
            else
            {
                for (size_t i = 0; i < undo_list[undo_position_ - 1].GetUndoLineCount(); i++)
                {
                    if (undo_list[undo_position_ - 1].GetUndoLineAt(i) != buffer_.GetLineAt(i))
                    {
                        no_modified = false;
                        break;
                    }
                }
            }
        }
        if (no_modified && !force)
        {
            return;
        }
        if (!playback_stack_.empty())//宏操作整体视为一个操作
        {
            if (!macro_has_effective_)
            {
                macro_has_effective_ = true;
                macro_restore_pos_ = pos;
            }
            return;
        }
        UnDo_ReDo u_r;
        u_r.Get_Do_Information(buffer_, window_);
        u_r.SetRestorePosition(pos);
        if (undo_position_ < undo_list.size())
        {
            if (saved_node_.has_value() && *saved_node_ >= undo_position_)
                saved_node_ = std::nullopt;
            undo_list.erase(undo_list.begin() + undo_position_, undo_list.end());
        }
        undo_list.push_back(u_r);
        undo_position_++;
        while (undo_list.size() > 100 && undo_position_ != 0)
        {
            undo_list.erase(undo_list.begin());
            undo_position_--;
            if (saved_node_.has_value())
            {
                if (*saved_node_ == 0)
                    saved_node_ = std::nullopt;
                else
                    --*saved_node_;
            }
        }
    }

    void Editor::Handle_UndoAndRedo(bool ruletype)
    {
        window_.Renew_Lastparser();
        size_t undocount{1};
        size_t previous_position = undo_position_;
        if (ruletype)
        {
            if (undo_position_ >= undo_list.size())
            {
                message_ = "No Undo Happened!";
                Position cursor = window_.GetCursor();
                window_.SetCurswant(buffer_.GetLineAt(cursor.row_), cursor.column_);
                return;
            }
            if (editoraction_.count_.has_value())
            {
                undocount = *editoraction_.count_;
            }
            if (undo_position_ + undocount >= undo_list.size() + 1)
            {
                message_ = "No enough undo,redo:" + std::to_string(undo_list.size() - undo_position_) + " steps";
                undo_position_ = undo_list.size();
            }
            else
            {
                message_ = "Redo Succeed!";
                undo_position_ += undocount;
            }
        }
        else
        {
            if (undo_position_ == 0 || undo_list.size() == 0)
            {
                message_ = "No Change Happened!";
                Position cursor = window_.GetCursor();
                window_.SetCurswant(buffer_.GetLineAt(cursor.row_), cursor.column_);
                return;
            }
            if (editoraction_.count_.has_value())
            {
                undocount = *editoraction_.count_;
            }
            if (undo_position_ == 1)
            {
                message_ = "No enough changes,undo:0 steps";
                message_ += "  " + undo_list[0].GetUndoTime(undo_list[0].GetTimeTag());
                Position cursor = window_.GetCursor();
                window_.SetCurswant(buffer_.GetLineAt(cursor.row_), cursor.column_);
                normal_parser_.Reset();
                editoraction_ = {};
                return;
            }
            if (undo_position_ - 1 < undocount)
            {
                message_ = "No enough changes,undo:" + std::to_string(undo_position_ - 1) + " steps";
                undo_position_ = 1;
            }
            else
            {
                message_ = "Undo Succeed!";
                undo_position_ -= undocount;
            }
        }
        message_ += "  " + undo_list[undo_position_ - 1].GetUndoTime(undo_list[previous_position - 1].GetTimeTag());
        Position restore_pos;
        if (ruletype)
            restore_pos = undo_list[undo_position_ - 1].GetRestorePosition();
        else
            restore_pos = undo_list[undo_position_].GetRestorePosition();
        undo_list[undo_position_ - 1].ApplyUndo(buffer_, window_, restore_pos);
        normal_parser_.Reset();
        editoraction_ = {};
    }
    void Editor::Handle_LineUndo()
    {
        window_.Renew_Lastparser();
        size_t undocount{1};
        size_t previous_position = undo_position_;
        if (undo_position_ <= 1 || undo_list.size() == 0)
        {
            return;
        }
        buffer_.copyLine(undo_list[undo_position_-2].GetUndoLineAt(window_.GetCursor().row_),window_.GetCursor().row_);
        window_.SetCursor(buffer_, window_.GetCursor(), false);
        normal_parser_.Reset();
        editoraction_ = {};
        DealUndoList(window_.GetCursor(), true);
    }
}