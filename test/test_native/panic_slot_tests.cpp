#include <gtest/gtest.h>

#include <atomic>
#include <thread>

#include <panic_slot.hpp>

TEST(PanicSlot, FirstTapAsksForWakeUp)
{
    PanicSlot slot;
    EXPECT_TRUE(slot.Request(PanicAction::STOP));
}

TEST(PanicSlot, SecondTapDoesNotAskForWakeUp)
{
    PanicSlot slot;
    EXPECT_TRUE(slot.Request(PanicAction::STOP));
    EXPECT_FALSE(slot.Request(PanicAction::STOP));
    EXPECT_FALSE(slot.Request(PanicAction::CLEAR));
}

TEST(PanicSlot, LastTapWins)
{
    PanicSlot slot;
    slot.Request(PanicAction::STOP);
    slot.Request(PanicAction::CLEAR);
    EXPECT_EQ(slot.Take(), PanicAction::CLEAR);
}

TEST(PanicSlot, TakeEmptiesTheSlot)
{
    PanicSlot slot;
    slot.Request(PanicAction::STOP);
    slot.Take();
    EXPECT_EQ(slot.Take(), PanicAction::NONE);
    EXPECT_TRUE(slot.Request(PanicAction::STOP));
}

TEST(PanicSlot, CancelEmptiesTheSlot)
{
    PanicSlot slot;
    slot.Request(PanicAction::STOP);
    slot.Cancel();
    EXPECT_EQ(slot.Take(), PanicAction::NONE);
    EXPECT_TRUE(slot.Request(PanicAction::CLEAR));
}

// The tapper is onPanicStop, the consumer wifiTask. pendingWakeUps models the queued PANIC_BUTTON messages: the
// consumer receives one (decrement) before it takes the slot, as wifiTask does.
TEST(PanicSlot, TwoThreadsNeverQueueTwoWakeUps)
{
    constexpr int taps = 200000;
    PanicSlot slot;
    std::atomic<int> pendingWakeUps{0};
    std::atomic<int> doubleWakeUps{0};
    std::atomic<int> emptyTakes{0};
    std::atomic<bool> tapperDone{false};
    PanicAction lastTapped = PanicAction::NONE;
    PanicAction lastTaken = PanicAction::NONE;

    std::thread tapper(
        [&]
        {
            for (int i = 0; i < taps; i++)
            {
                lastTapped = (i % 2 == 0) ? PanicAction::STOP : PanicAction::CLEAR;
                if (slot.Request(lastTapped) && ++pendingWakeUps > 1)
                {
                    doubleWakeUps++;
                }
            }
            tapperDone = true;
        });

    std::thread consumer(
        [&]
        {
            while (!(tapperDone && pendingWakeUps == 0))
            {
                if (pendingWakeUps > 0)
                {
                    pendingWakeUps--;
                    PanicAction taken = slot.Take();
                    if (taken == PanicAction::NONE)
                    {
                        emptyTakes++;
                    }
                    else
                    {
                        lastTaken = taken;
                    }
                }
            }
        });

    tapper.join();
    consumer.join();

    EXPECT_EQ(doubleWakeUps, 0);
    EXPECT_EQ(emptyTakes, 0);
    EXPECT_EQ(slot.Take(), PanicAction::NONE);
    EXPECT_EQ(lastTaken, lastTapped);
}
