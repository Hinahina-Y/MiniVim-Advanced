#include <fstream>

#include "Buffer.hpp"
#include "TextLayout.hpp"

namespace sjtu
{

    Buffer::Buffer(const std::filesystem::path &path)
    {
        ReadFile(path);
        // 从path指向的文件构造Buffer,你需要打开文件并且把文件内容填充进Buffer,并正确初始化一些状态.
        // 注意path可能为空的边界情况
    }

    Buffer::Buffer(std::vector<std::string> lines, std::filesystem::path path)
    {
        // 暂时不知道有什么作用
    }

    void Buffer::copyBuffer(const std::vector<std::string> &lines)
    {
        lines_ = lines;
    }

    void Buffer::ReadFile(const std::filesystem::path &path)
    {
        ClearLineSnapshot();
        lines_.clear();
        path_ = path;
        if (path.empty())
        {
            lines_.push_back("");
            return;
        }
        std::string line;
        std::ifstream in(path);
        while (std::getline(in, line))
        {
            if (!line.empty() && line.back() == '\r') // 防止Windows文件带换行\r\n
            {
                line.pop_back();
            }
            lines_.push_back(line);
        }
        if (lines_.empty())
        {
            lines_.push_back("");
        }
    }

    void Buffer::EditFile(const std::filesystem::path &path)
    {
        if (path.empty())
        {
            ReadFile(path_);
            return;
        }
        ReadFile(path);
    }

    void Buffer::copyLine(const std::string &line, size_t row)
    {
        if (row > lines_.size())
            return;
        if (row == lines_.size())
            lines_.push_back(line);
        else
            lines_[row] = line;
        return;
    }

    std::size_t Buffer::GetLineCount() const
    {
        // 返回文件行数
        return lines_.size();
    }

    const std::string &Buffer::GetLineAt(std::size_t row) const
    {
        if (row >= lines_.size())
        {
            static const std::string emptyLine = "";
            return emptyLine;
        }
        // 返回第row行的内容
        return lines_[row];
    }

    std::string Buffer::GetDisplayName() const
    {
        // 返回文件名,若是新文件,返回"[No Name]"
        if (path_.empty())
        {
            return "[No Name]";
        }
        return path_.filename().string();
    }

    bool Buffer::IsModified() const
    {
        // 返回文件和上次保存比起来是否被修改过
        if (path_.empty())
        {
            return !(lines_.size() == 1 && lines_[0] == "");
        }
        std::string line;
        std::ifstream in(path_);
        int lines_index = 0;
        while (std::getline(in, line))
        {
            if (!line.empty() && line.back() == '\r') // 防止Windows文件带换行\r\n
            {
                line.pop_back();
            }
            if (lines_index >= lines_.size() || lines_[lines_index] != line)
            {
                return true;
            }
            lines_index++;
        }
        if (lines_index != lines_.size())
        {
            if (lines_index + 1 == lines_.size() && lines_[lines_index] == "")
            {
                return false;
            }
            return true;
        }
        return false;
    }

    void Buffer::InsertCharacter(std::size_t row, std::size_t column, char value)
    {
        if (row >= lines_.size() || column > lines_[row].size() + 1)
        {
            // 越界,暂时不知道如何处理
            return;
        }
        lines_[row].insert(lines_[row].begin() + column, value);
        // 在第row行第col列插入一个value, 注意越界检查
        return;
    }

    void Buffer::InsertCharacters(std::size_t row, std::size_t column, char value, size_t sum = 1)
    {
        if (row >= lines_.size() || column > lines_[row].size() + 1)
        {
            return;
        }
        lines_[row].insert(lines_[row].begin() + column, sum, value);
        // 在第row行第col列插入sum个value
        return;
    }

    void Buffer::InsertString(std::size_t row, std::size_t column, std::string_view s)
    {
        if (row >= lines_.size() || column > lines_[row].size())
        {
            return;
        }
        lines_[row].insert(column, s);
    }

    void Buffer::InsertLines(std::size_t row, const std::vector<std::string> &insert_lines)
    {
        if (row > lines_.size())
        {
            return;
        }
        lines_.insert(lines_.begin() + row, insert_lines.begin(), insert_lines.end());
    }

    void Buffer::EraseCharacter(std::size_t row, std::size_t column) // 在这个位置按下删除
    {
        if (row >= lines_.size() || column > lines_[row].size())
        {
            throw std::runtime_error("越界了！");
            return;
            // 越界
        }
        lines_[row].erase(column - 1, 1);
    }

    void Buffer::EraseLines(std::size_t row_up, std::size_t row_down) // 删除行[row_up,row_down)
    {
        if (row_down <= row_up || row_up >= lines_.size())
        {
            return;
        }
        if (row_down > lines_.size())
        {
            row_down = lines_.size();
        }
        if (row_up < 0)
        {
            row_up = 0;
        }
        lines_.erase(lines_.begin() + row_up, lines_.begin() + row_down);
        if (lines_.empty())
        {
            lines_.push_back("");
        }
        mark_.DeleteMark(row_up, row_down); // 处理这些行的mark标记
    }

    void Buffer::EraseCharacters(std::size_t row, std::size_t column_left, std::size_t column_right) // 删除[left,right)的字母.
    {
        if (column_right <= column_left && column_left >= lines_[row].size())
        {
            return;
        }
        if (column_right > lines_[row].size())
        {
            column_right = lines_[row].size();
        }
        if (column_left < 0)
        {
            column_left = 0;
        }
        lines_[row].erase(lines_[row].begin() + column_left, lines_[row].begin() + column_right);
    }

    // 删除[left,right)的字母,这里left，right是两个坐标，中间字母指的是向右行走（允许跨行时会遇到的字母).传入数据建议保证left<right
    void Buffer::EraseCharacters(std::size_t row_left, std::size_t column_left, std::size_t row_right, std::size_t column_right)
    {
        bool crossline = false;
        if (row_left > row_right || (row_left == row_right && column_left >= column_right))
        {
            std::swap(row_left, row_right);
            std::swap(column_left, column_right);
            column_left++;
            column_right++; // 保证[left,right)
        }
        if (row_right >= lines_.size())
        {
            row_right = lines_.size() - 1;
            column_right = lines_[row_right].size() + 1;
        }
        if (column_left >= lines_[row_left].size())
        {
            column_left = lines_[row_left].size();
        }
        if (column_right > lines_[row_right].size())
        {
            column_right = lines_[row_right].size();
            crossline = true;
        }
        if (row_left == row_right)
        {
            lines_[row_left].erase(lines_[row_left].begin() + column_left, lines_[row_left].begin() + column_right);
            if (crossline)
                JoinLine(row_left);
        }
        else
        {
            lines_[row_left].erase(lines_[row_left].begin() + column_left, lines_[row_left].end());
            lines_[row_right].erase(lines_[row_right].begin(), lines_[row_right].begin() + column_right);
            EraseLines(row_left + 1, row_right);
            JoinLine(row_left);
            if (crossline)
                JoinLine(row_left);
        }
        if (lines_.empty())
        {
            lines_.push_back("");
        }
    }

    void Buffer::EraseIndent(std::size_t row, size_t sum) // 第row行s删除sum列的缩进，一个缩进是8列
    {
        size_t count{0};
        if (row >= lines_.size())
        {
            return;
        }
        while (count < sum)
        {
            if (lines_[row].size() == 0 || (lines_[row][0] != '\t' && lines_[row][0] != ' '))
            {
                return;
            }
            count = NextScreenColumn(count, lines_[row][0]);
            EraseCharacter(row, 1);
        }
        return;
    }

    void Buffer::ReplaceCharacter(std::size_t row, std::size_t column, char value)
    {
        lines_[row][column] = value;
    }

    void Buffer::SplitLine(std::size_t row, std::size_t column)
    {
        // 在第row行第col列分割,即在此处敲了回车键
        if (row >= lines_.size())
        {
            lines_.push_back("");
            return;
        }
        std::string line_new = lines_[row].substr(column);
        lines_[row] = lines_[row].substr(0, column);
        lines_.insert(lines_.begin() + row + 1, line_new);
        mark_.EditMark(row + 1, 1);
    }

    void Buffer::JoinLine(std::size_t row)
    {
        // 把第row + 1行合并进第row行
        if (row + 1 >= lines_.size())
        {
            return;
        }
        lines_[row] += lines_[row + 1];
        lines_.erase(lines_.begin() + row + 1);
        mark_.EditMark(row + 1, -1);
    }

    void Buffer::Achieve_LineUndo(std::size_t row, std::string line)
    {
        lines_[row] = line;
    }

    bool Buffer::Same_path(const std::filesystem::path &path) const
    {
        return path_ == path;
    }

    void Buffer::Save()
    {
        // 把文件内容保存, 直接调用WriteTo方法
        WriteTo(path_);
    }

    void Buffer::SaveAs(const std::filesystem::path &path)
    {
        WriteTo(path);
        if (path_.empty())
            path_ = path;
    }

    void Buffer::NoExNewlineSaveAs(const std::filesystem::path &path)
    {
        NoExNewlineWriteTo(path);
        if (path_.empty())
            path_ = path;
    }

    void Buffer::WriteTo(const std::filesystem::path &path) const
    {
        // 实际将缓冲区中的内容写入path指向的文件中
        if (path.empty())
        {
            throw std::runtime_error("Error:No File Name.");
        }
        std::ofstream out(path);
        if (!out)
        {
            throw std::runtime_error("Error:Failed to open file.");
        }
        for (size_t i = 0; i + 1 < lines_.size(); i++)
        {
            out << lines_[i] << '\n';
        }
        out << lines_[lines_.size() - 1];
        if (lines_[lines_.size() - 1] != "")
        {
            out << '\n';
        }
        if (!out)
        {
            throw std::runtime_error("Error:File Error.");
        }
        return;
    }

    void Buffer::NoExNewlineWriteTo(const std::filesystem::path &path) const
    {
        // 实际将缓冲区中的内容写入path指向的文件中
        if (path.empty())
        {
            throw std::runtime_error("Error:No File Name.");
        }
        std::ofstream out(path);
        if (!out)
        {
            throw std::runtime_error("Error:Failed to open file.");
        }
        for (size_t i = 0; i + 1 < lines_.size(); i++)
        {
            out << lines_[i] << '\n';
        }
        out << lines_[lines_.size() - 1];
        if (!out)
        {
            throw std::runtime_error("Error:File Error.");
        }
        return;
    }

} // namespace sjtu
