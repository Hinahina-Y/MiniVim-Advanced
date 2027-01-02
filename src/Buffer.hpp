#ifndef MINIVIM_BUFFER_HPP
#define MINIVIM_BUFFER_HPP

#include <filesystem>
#include <vector>

#include "Mark.hpp"

namespace sjtu
{
    class Buffer
    {
        /*
        Buffer.cpp
        Buffer即缓冲区.在我们的MiniVim中,Buffer是用来存储文件的实际内容的
        我们保证在Buffer中只含有可打印字符,即[0x20, 0x7E]以及\t
        我们约定,当你MiniVim打开一个不含有内容的文件时,不应该让lines_.empty(),而应该让lines含有一个空的string作为占位.即表明文件当前只有一行且是空行
        */
    public:
        explicit Buffer(const std::filesystem::path &path = {});
        explicit Buffer(std::vector<std::string> lines, std::filesystem::path path = {});

        std::size_t GetLineCount() const;
        const std::string &GetLineAt(std::size_t row) const;
        std::string GetDisplayName() const;
        bool HasFileName() const { return !path_.empty(); }
        bool IsModified() const;

        void copyBuffer(const std::vector<std::string> &lines);
        void copyLine(const std::string &line, size_t row);

        void InsertCharacter(std::size_t row, std::size_t column, char value);
        void InsertCharacters(std::size_t row, std::size_t column, char value, size_t sum); // 插入sum个value
        void InsertString(std::size_t row, std::size_t column, std::string_view s);         // 插入s
        void InsertLines(std::size_t row, const std::vector<std::string> &insert_lines);    // 插入一段
        void EraseCharacter(std::size_t row, std::size_t column);
        void EraseLines(std::size_t row_up, std::size_t row_down);                                                            // 删除行[row_up,row_down)
        void EraseCharacters(std::size_t row, std::size_t column_left, std::size_t column_right);                             // 删除[left,right)的字母.
        void EraseCharacters(std::size_t row_left, std::size_t column_left, std::size_t row_right, std::size_t column_right); // 删除[left,right)的字母.
        void EraseIndent(std::size_t row, size_t sum);
        void ReplaceCharacter(std::size_t row, std::size_t column, char value); // 替换字符
        void SplitLine(std::size_t row, std::size_t column);
        void JoinLine(std::size_t row);
        void Achieve_LineUndo(std::size_t row, std::string line);
        bool Same_path(const std::filesystem::path &path) const;//检测保存地址是否相同
        void Save();
        void SaveAs(const std::filesystem::path &path); // 保存地址
        void NoExNewlineSaveAs(const std::filesystem::path &path); // 保存地址
        void ReadFile(const std::filesystem::path &path = {});
        void EditFile(const std::filesystem::path &path);

        Mark mark_;

        // U 的行快照：每个 Buffer 独立维护一份，不按行维护历史
        struct LineSnapshot
        {
            bool valid{false};
            size_t row_{0};
            std::string content_{};
            size_t column_{0};
        };
        LineSnapshot &GetLineSnapshot() { return line_snapshot_; }
        const LineSnapshot &GetLineSnapshot() const { return line_snapshot_; }
        void ClearLineSnapshot() { line_snapshot_ = LineSnapshot{}; }

    private:
        void WriteTo(const std::filesystem::path &path) const;
        void NoExNewlineWriteTo(const std::filesystem::path &path) const;

        std::vector<std::string> lines_; // 文件每行的字符内容,不包含末尾换行符
        std::filesystem::path path_;     // 打开文件的路径
        LineSnapshot line_snapshot_;
    };

} // namespace sjtu

#endif // MINIVIM_BUFFER_HPP
