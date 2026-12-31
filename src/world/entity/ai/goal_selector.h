
#ifndef MCPSP_WORLD_ENTITY_AI_GOAL_SELECTOR_H
#define MCPSP_WORLD_ENTITY_AI_GOAL_SELECTOR_H

#include <vector>

class Goal;

class GoalSelector {
public:
    GoalSelector() {}
    ~GoalSelector();

    void addGoal(int priority, Goal* goal, bool owned = true);
    void tick();

    // Offsets the NEW_GOAL_RATE selection scan by a stable per-entity phase
    // so a pen full of same-age mobs does not run every expensive goal scan
    // on the same frame. Does not change how often running goals tick().
    void setSelectionPhase(int phase);

private:
    struct Entry {
        Goal* goal;
        int   priority;
        bool  owned;
        bool  running;
        Entry(int p, Goal* g, bool o) : goal(g), priority(p), owned(o), running(false) {}
    };

    bool canUseInSystem(const Entry& e) const;

    static bool canCoExist(const Entry& a, const Entry& b);

    std::vector<Entry> goals;
    enum { NEW_GOAL_RATE = 3 };
    int tickCount = 0;
    int phaseOffset = 0;
};

#endif
