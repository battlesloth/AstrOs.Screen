#ifndef __PANIC_SLOT_HPP
#define __PANIC_SLOT_HPP

#include <atomic>

enum class PanicAction : int
{
    NONE,
    STOP,
    CLEAR
};

// The Panic button's pending action; the last tap wins. A tap swaps its action in and posts a wake-up only when the
// slot was empty, and the consumer empties the slot when it takes the wake-up. So at most one wake-up is queued, and
// an action is never left without one. Front-of-queue sends run newest-first, which with one message per tap could
// send a leftover Clear after a later Panic.
class PanicSlot
{
private:
    std::atomic<int> action{(int)PanicAction::NONE};

public:
    // Returns true when the caller must post a wake-up.
    bool Request(PanicAction next)
    {
        return action.exchange((int)next) == (int)PanicAction::NONE;
    }

    // For the tap whose wake-up couldn't be posted. Nothing else can touch the slot then: no wake-up is queued.
    void Cancel()
    {
        action.store((int)PanicAction::NONE);
    }

    PanicAction Take()
    {
        return (PanicAction)action.exchange((int)PanicAction::NONE);
    }
};

#endif
