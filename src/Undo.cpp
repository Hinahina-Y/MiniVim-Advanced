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

    void Editor::UpdateLineSnapshotOnEdit(const Position &restore_pos)
    {
        if (!has_pre_edit_capture_)
            return;
        auto &snapshot = buffer_.GetLineSnapshot();
        // 普通换行/合并类编辑改变了行数时,原来的“目标行”已不能代表同一行;
        // 不应把插入/删除前的旧行内容继续保留为 U 的基线。
        // o/O 的特例由 line_snapshot_override_ 显式指定新行,仍然照常建立快照。
        if (!line_snapshot_override_ && pre_edit_lines_.size() != buffer_.GetLineCount())
        {
            snapshot = Buffer::LineSnapshot{};
            line_snapshot_override_ = false;
            return;
        }
        size_t target_row = line_snapshot_override_ ? line_snapshot_override_row_ : restore_pos.row_;
        std::string target_content;
        if (line_snapshot_override_)
            target_content = line_snapshot_override_content_;
        else if (restore_pos.row_ < pre_edit_lines_.size())
            target_content = pre_edit_lines_[restore_pos.row_];
        size_t target_column = line_snapshot_override_ ? line_snapshot_override_column_ : restore_pos.column_;
        if (!snapshot.valid || snapshot.row_ != target_row)
        {
            snapshot.valid = true;
            snapshot.row_ = target_row;
            snapshot.content_ = target_content;
            snapshot.column_ = target_column;
        }
        line_snapshot_override_ = false;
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
        bool command_changed = !no_modified;
        if (has_pre_edit_capture_)
        {
            command_changed = false;
            if (pre_edit_lines_.size() != buffer_.GetLineCount())
            {
                command_changed = true;
            }
            else
            {
                for (size_t i = 0; i < pre_edit_lines_.size(); i++)
                {
                    if (pre_edit_lines_[i] != buffer_.GetLineAt(i))
                    {
                        command_changed = true;
                        break;
                    }
                }
            }
        }
        if (!playback_stack_.empty())//宏操作整体视为一个操作
        {
            if (!command_changed && !force)
            {
                has_pre_edit_capture_ = false;
                line_snapshot_override_ = false;
                return;
            }
            if (has_pre_edit_capture_)
                UpdateLineSnapshotOnEdit(pos);
            has_pre_edit_capture_ = false;
            if (!macro_has_effective_)
            {
                macro_has_effective_ = true;
                macro_restore_pos_ = pos;
            }
            return;
        }
        if (no_modified && !force)
        {
            has_pre_edit_capture_ = false;
            line_snapshot_override_ = false;
            return;
        }
        if (has_pre_edit_capture_ && (command_changed || force))
            UpdateLineSnapshotOnEdit(pos);
        has_pre_edit_capture_ = false;
        line_snapshot_override_ = false;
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
        has_pre_edit_capture_ = false;
        Position pre_cursor = window_.GetCursor();
        Buffer::LineSnapshot snapshot = buffer_.GetLineSnapshot();
        if (!snapshot.valid || snapshot.row_ > buffer_.GetLineCount())
        {
            window_.SetCurswant(buffer_.GetLineAt(pre_cursor.row_), pre_cursor.column_);
            normal_parser_.Reset();
            editoraction_ = {};
            return;
        }

        size_t target_row = snapshot.row_;
        std::string pre_content;
        if (target_row < buffer_.GetLineCount())
            pre_content = buffer_.GetLineAt(target_row);
        std::string restore_content = snapshot.content_;
        size_t saved_column = snapshot.column_;

        Buffer::LineSnapshot next_snapshot;
        next_snapshot.valid = true;
        next_snapshot.row_ = target_row;
        next_snapshot.content_ = pre_content;
        next_snapshot.column_ = pre_cursor.row_ == target_row ? pre_cursor.column_ : saved_column;

        buffer_.copyLine(restore_content, target_row);
        window_.SetCursor(buffer_, {target_row, saved_column}, false);
        window_.EnsureCursorVisible(buffer_);
        Position new_cursor = window_.GetCursor();
        window_.SetCurswant(buffer_.GetLineAt(new_cursor.row_), new_cursor.column_);
        buffer_.GetLineSnapshot() = next_snapshot;

        normal_parser_.Reset();
        editoraction_ = {};
        DealUndoList(pre_cursor, true);
    }
}