/*
Window.hpp
Window保存光标位置和正文的可见区域,根据Buffer的行数和行长限制移动范围.
移动只改变光标和视口,文件内容的修改由Buffer完成.
*/
#ifndef MINIVIM_WINDOW_HPP
#define MINIVIM_WINDOW_HPP

#include "Buffer.hpp"
#include "Types.hpp"
#include <optional>

namespace sjtu
{

    namespace Assist
    { // 一些辅助函数
        int WordJudge(char c, bool rule_type);
        int Braces(char c);
        char ShiftLetterCase(char c);
    }

    class Window
    {

    public:
        void Resize(ScreenSize terminal_size);

        void ApplyMotion(const Buffer &buffer, Motion motion);
        bool ApplyMotion(const Buffer &buffer, Motion motion, size_t count, bool allow_line_end = true);
        bool MotionFailed(const Buffer &buffer, Motion motion, size_t count);

        void ApplyMoveword(const Buffer &buffer, Motion motion, bool rule_type, size_t count);

        void ApplyJumpto(const Buffer &buffer, Motion motion, ActionType type, size_t count);

        bool ApplyShift(Buffer &buffer, Motion motion, size_t count);
        void ApplyReplace(Buffer &buffer,char c,Position start_pos,Position end_pos);//[start,end)
        

        Position Parenthesis_Matching(const Buffer &buffer) const;
        Position String_searching(const Buffer &buffer, Motion motion, std::string search_string);

        void EnsureCursorVisible(const Buffer &buffer);
        void SmartScrollAfterMotion(const Buffer &buffer, size_t old_top);
        void AdjustViewport(const Buffer &buffer, Motion motion, ActionType type, size_t count, bool Has_Count);

        void ApplyDelete(Buffer &buffer, Motion motion, std::optional<ActionType> type, size_t count, bool Is_Change);
        void ApplyIndent(Buffer &buffer, Motion motion, std::optional<ActionType> type, bool Is_Indent, size_t count);
        void ApplyIndentRange(Buffer &buffer, size_t first_row, size_t last_row, bool Is_Indent);
        void ApplySearch(Buffer &buffer, Motion motion, std::string search_string, size_t count);


        void Renew_Lastparser(char lastparser);                // 记录上一个按键
        void Renew_Lastparser();                               // 清空按键记录
        std::string GetBottomValue() const;
        std::optional<std::string> GetLastparser() const;

        // allow_line_end为true时允许停在最后一个字符之后,供插入模式使用
        void SetCursor(const Buffer &buffer, Position position, bool allow_line_end);
        // 跳转式设置光标：光标移出视口且需要滚动超过半屏时居中目标行
        void SetCursorSmart(const Buffer &buffer, Position position, bool allow_line_end);
        void SetAnchor(Position position);
        void SetCurswant(const std::string& line,size_t buffer_column);
        const Position &GetCursor() const;
        const Position &GetAnchor() const;
        const Viewport &GetViewport() const;

    private:
        void MoveLeft(const Buffer &buffer, size_t count);
        void MoveRight(const Buffer &buffer, size_t count);
        void MoveUp(const Buffer &buffer, size_t count);
        void MoveDown(const Buffer &buffer, size_t count);
        void DeleteCharacters(Buffer &buffer, Motion motion, size_t count); // 一个更为具体的delete操作
        void DeleteLineRange(Buffer &buffer, size_t first_row, size_t end_row, bool Is_Change);
        void SetCursorToFirstNoblank(const Buffer &buffer, size_t row);

        Position cursor_{};        // Buffer中的光标位置
        Viewport viewport_{};      // 正文可见区域及其滚动偏移
        size_t desired_column_{0}; // 上下移动时希望保持的显示列,经过短行时也保留这个目标

        std::optional<std::string> Last_parser_{}; // 记录之前的按键

        Position anchor_; // 用于Visual Mode，记录锚点
    };

} // namespace sjtu

#endif // MINIVIM_WINDOW_HPP
