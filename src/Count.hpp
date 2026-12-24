#ifndef MINIVIM_COUNT_HPP
#define MINIVIM_COUNT_HPP

#include <optional>

#include "Types.hpp"

namespace sjtu
{

    struct CountSlot
    {
        bool has_{false};
        size_t value_{0};

        bool PushDigit(size_t digit)
        {
            if (!has_)
            {
                if (digit == 0)
                    return false;
                has_ = true;
                value_ = digit;
                return true;
            }
            if (value_ > (Count_MAX - digit) / 10)
                value_ = Count_MAX;
            else
                value_ = value_ * 10 + digit;
            return true;
        }

        void Clear()
        {
            has_ = false;
            value_ = 0;
        }
    };

    inline std::optional<size_t> MultiplyCounts(const CountSlot &left, const CountSlot &right)
    {
        if (!left.has_ && !right.has_)
            return std::nullopt;
        const size_t a = left.has_ ? left.value_ : 1;
        const size_t b = right.has_ ? right.value_ : 1;
        if (a > Count_MAX / b)
            return Count_MAX;
        return a * b;
    }

} // namespace sjtu

#endif // MINIVIM_COUNT_HPP
