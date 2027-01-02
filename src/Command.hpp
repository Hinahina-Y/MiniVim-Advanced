/*
Command.hpp
用来将NormalMode下的用户输入转化成Editor可以看懂的EditorAction
*/
#ifndef MINIVIM_COMMAND_HPP
#define MINIVIM_COMMAND_HPP

#include <optional>
#include <filesystem>

#include "Count.hpp"
#include "Key.hpp"
#include "Types.hpp"

namespace sjtu
{

    // ActionKind是给NormalMode的用户命令的简单枚举类
    enum class ActionKind
    {
        // 这些是Basic部分需要的ActionKind,None是占位符,Move表示包括hjkl在内的移动,后面分别对应i,a,:
        None,
        Move,
        InsertBefore,
        InsertAfter,
        InsertValue,
        EnterCommandLine,
        Undo,
        Redo,
        Replace,   // 替代
        Backspace, // 回退
        Delete,    // 删除
        Jump_To,   // 跳转至
        MergeLine, // 合并两行 only for J
        Move_word, // 按词移动
        Move_WORD, // 按WORD移动
        Indent,    // 缩进
        Unindent,  // 减少缩进
        Mark,
        Search, // 搜索
        Shift,  // 切换大小写
        Copy,
        Paste,
        Adjust,           // 调整viewport
        Waiting_Argument, // 等待参数，并不是实际行动，而是一个用于处理指令的kind
        Recording, //准备录制宏
        Play,      //播放宏
        ShiftMode,//切换模式
        Undefined,
        // 在Advanced部分中你很可能需要添加别的ActionKind
    };

    // EditorAction是在NormalMode下我们的Editor真正收到的指令,在Editor中会根据传入的Action的不同让各模块做出对应的处理
    struct EditorAction
    {
        ActionKind kind_{ActionKind::None};
        std::optional<Motion> motion_{};
        std::optional<size_t> count_{};    // 数量
        std::optional<ActionType> type_{}; // 实现方式
        Mode into_mode_{Mode::Normal};     // 改变模式
        char argument_name_{'"'};
        // 当kind_ = Move时,motion_才有意义,在Basic中表示移动方向(Motion的定义你可以右键跳转查看)
        // EditorAction和ActionKind分层设计是为了可扩展性,Basic部分的命令都是单个按键,但在Advanced部分中你会遇到多按键命令的情况,
        // 这时候就会遇到按键的pending,比如dw,你可以先构造一个EditorAction存储kind_=Delete,等用户输入motion后令motion=w.
        // 在Advanced部分中你很可能需要添加新的字段,比如std::optional<Count> count_{};
    };

    class NormalModeParser
    {
        // 这个类用来处理用户按键的输入,对于Basic部分,每传入一个key你都可以让它生成一个完整的EditorAction(因为我们目前只支持单按键指令)
        // 在Advanced部分中你很可能需要给已有接口添加多按键的逻辑/添加新的接口
    public:
        // 把用户传入的新的key喂给parser,从parser生成当前的EditorAction,稍后转给Editor执行
        // 这是核心接口,适合扩展和沿用
        EditorAction Feed(KeyEvent key);
        void Reset();
        void SetMode(Mode mode);
        bool Pending() const;

    private:
        enum class PendingPrefix
        {
            None,
            G,
            Z,
            Register,
        };

        EditorAction FeedCommand(KeyEvent key);
        EditorAction FeedOperator(KeyEvent key);
        EditorAction FeedG(KeyEvent key);
        EditorAction FeedZ(KeyEvent key);
        EditorAction Finish(EditorAction action, std::optional<size_t> count);
        EditorAction FinishOperator(Motion motion, ActionType type, std::optional<size_t> count);
        std::optional<size_t> PrefixCount() const;
        std::optional<size_t> RawPrefixCount() const;
        bool InVisual() const;

        CountSlot prefix_count_{};
        CountSlot operator_count_{};
        std::optional<char> operator_{};
        PendingPrefix pending_prefix_{PendingPrefix::None};
        std::optional<char> register_name_{};
        Mode mode_{Mode::Normal};
    };

    inline bool operator==(const EditorAction &a, const EditorAction &b)
    {
        return a.kind_ == b.kind_ && a.motion_ == b.motion_ && a.count_ == b.count_ && a.type_ == b.type_ && a.into_mode_ == b.into_mode_ && a.argument_name_ == b.argument_name_;
    }

    inline bool operator==(const EditorAction &a, const KeyEvent &b)
    {
        NormalModeParser _Temporary_parser;
        return a==_Temporary_parser.Feed(b);
    }

} // namespace sjtu

#endif // MINIVIM_COMMAND_HPP
