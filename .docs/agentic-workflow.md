# Agentic Development Workflow

**Scope:** how work gets decomposed, sized, tracked, and verified in this repo when the implementer is a coding agent (Claude Code). This doc owns the rationale; `CLAUDE.md` carries the condensed standing orders loaded every session. Adopted 2026-12-05, ported from AstrOs.ESP's workflow (same doc name there, itself ported from AstrOs.Server's). All three repos run the same system.

---

## 1. Sizing replaces estimating

Story points estimate human effort; agents don't have velocity in that sense. What survives from estimation is what points secretly enforced: a **complexity cap on any single unit of work**. For humans, the failure mode of an oversized story is schedule overrun. For agents it's **context exhaustion and drift**: too many concerns in one session, earlier decisions fall out of the working set, and the agent quietly contradicts itself. Agents don't run out of weeks; they run out of coherent context.

Decomposition keeps its second job: **forced design thinking**. Splitting a big task is how the seams get discovered. In this codebase the seams are the queue boundaries in `main.cpp` (`wifiQueue`, `uiQueue`), the LVGL lock, the generated-UI line (`main/ui/`), and the HTTP contract with AstrOs.Server.

### The five sizing rules

A task is correctly sized when **all** of these hold. If any fails, decompose further.

1. **One session, with headroom.** The task fits comfortably in a single focused agent session.
2. **Zero unmade architectural decisions.** Implementation choices only. If an architectural decision lurks inside, split until it surfaces as its own human-reviewed step. Decisions surface to Jeff; they don't get made mid-implementation.
3. **Independently verifiable.** A concrete check proves the task is done: `./idf.sh build` passes, a unit test is green, a bench behavior holds on the Screen. **Verifiability is to agents what estimability is to humans:** an unverifiable task is one an agent can plausibly hallucinate completing. Verification is written down before work starts.
4. **Pinned interfaces.** The contracts the task touches are fixed before it begins. The hardest contracts in this repo cross boundaries that won't forgive drift:
   - the HTTP sync / script-trigger contract with AstrOs.Server
   - NVS layouts on Screens already in the field (`svc_config_t`, API key, host, use-gateway)
   - the partition table
   - the release artifact names (AstrOs.Server or an OTA path will build URLs from them)
   - the LVGL lock rule (every LVGL call holds `xGuiSemaphore`)

   If a contract doesn't exist yet, the *first* task is "design and pin the contract". That's a review-gated task producing a document (a spec in `.docs/specs/`), not code.
5. **Reviewable by the human.** Small enough that Jeff will actually read the diff. Review capacity is the bottleneck, not generation capacity.

---

## 2. Three tiers

| Tier | When | Artifact |
|------|------|----------|
| **Quick** | Small, minimally invasive fixes during bench testing or feature review: logging tweaks, copy changes, typo fixes, stack-size bumps driven by an observed high-water-mark warning | None. Fix it on the active branch. If it grows, stop and promote to a task. |
| **Task** | Anything else that passes the five sizing rules as one unit | One file: `.docs/tasks/T-NNN-<slug>.md` |
| **Project** | Work that fails the sizing rules and must split into multiple tasks | A `PLAN.md` section + a seam-discovery session producing several task files |

Quick-tier changes don't appear in `PLAN.md`; git history covers them.

**Task IDs are per-repo.** AstrOs.ESP and AstrOs.Server each have their own `T-NNN` sequence, so a Screen `T-004` and an ESP `T-004` are unrelated. Cross-repo references say which repo: "Server T-014".

---

## 3. The backlog lives in the repo

Task descriptions are effectively **prompts**, so they belong versioned next to the code, written with agent-grade context. A three-line card is a bad prompt.

- **`PLAN.md`** at repo root is the authoritative status view (format in §5).
- **`.docs/tasks/`** holds one markdown file per open task. On completion (verified, merged, checkbox flipped) the file moves to `.docs/tasks/completed/`. It remains the record of what was asked for, which is useful when a regression appears.
- **`.docs/specs/`** holds designs (`YYYYMMDD-HHMM-<topic>-design.md`) that tasks consume.
- Task IDs are `T-NNN`, allocated sequentially: next = max existing anywhere in `.docs/tasks/` (including `completed/`) plus 1. The ID links file → branch (`feature/T-NNN-<slug>`) → PR title (`T-NNN: <title>`) → `PLAN.md` checkbox → Log entry.

### Task file template

Template at [`.docs/templates/task.md`](./templates/task.md). Sections:

- **Context:** why this work exists; links to specs, bench observations, the `PLAN.md` project section.
- **Contract (pinned — do not change):** the interfaces this task touches but must not alter. If the contract seems wrong, stop and raise it; never adapt it silently.
- **Task:** what to do, stated tightly.
- **Acceptance criteria:** checkboxes the agent ticks as each is verified, before the PR opens.
- **Out of scope:** not decoration. It's the guardrail that keeps an agent from "helpfully" wandering into adjacent work (a drive-by fix in the code it happens to be reading) and colliding with a task that hasn't happened yet. Adjacent improvements go in a note or the `PLAN.md` Backlog, not the diff.
- **Verification:** the concrete commands and bench checks that prove completion, written before work starts. Typical shape: `./idf.sh build` passes; unit tests green; bench: \<action on the Screen\> → \<observable result on screen or monitor\>.
- **Implementation checklist:** added when work *starts* (not at authoring time); checked off and committed as work proceeds. Card and plan are one document.

Everything above the checklist is written and committed **before implementation code**. That's the "commit the plan first" rule in its current form. (Claude Code's in-session plan mode writes scratch drafts to `~/.claude/plans/`; those are ephemeral. The committed task file is the source of truth.)

### QA lifecycle

Completing a task includes updating the owning feature's manual QA plan in `.docs/qa/` (creating it if the feature is new): hands-on steps with expected results, runnable by someone who didn't build it. There is no per-task QA intermediate; the feature plans are the living regression suite. Where logic can be tested off-device (host unit tests), those tests are the first line of defense; QA plans cover end-to-end behavior on the Screen on top of them, never instead.

### Review gates

CI PR validation and `superpowers:requesting-code-review` run exactly as specified in `CLAUDE.md`. Copilot review on a PR is Jeff's manual option at the gate, not a standing rule.

---

## 4. Decomposition workflow (project tier)

Per project (or project phase), before any implementation:

1. **Seam-discovery session** (Jeff + agent, via `superpowers:brainstorming`): split the scope against the five sizing rules until every piece passes. Design questions surfacing here is the point. Contracts get pinned into `.docs/specs/` before implementation tasks consume them.
2. **Write the task files**, each with context, pinned contract, acceptance criteria, out-of-scope, and verification.
3. **Order by dependency**, noting which tasks pin contracts that later tasks consume.
4. **Implement one task per session.** Fresh session per task unless tasks are trivially small and share context.
5. **Review gate per task:** Jeff reads the diff on the PR, verification runs green, the `PLAN.md` checkbox flips. No batching reviews across tasks.

**Split at the natural seams**, not arbitrary counts. The phasing for a feature that crosses layers:

- Server contract / data handling (HTTP client, parsing, storage)
- task and queue wiring (`main.cpp` and the module it belongs in)
- UI (screens, events)
- hardware QA plan

Each phase compiles, ships, and is testable on its own.

**Rolling wave, one phase deep.** Fully decompose a phase at its start, not before. Future phases stay as scope lines in `PLAN.md`. Exception: **cross-phase and cross-repo contracts pin early.** A change to what the Screen fetches from AstrOs.Server gets its design task up front, coordinated with the Server repo's plan, even when most consuming features come later. Contracts early, tickets late.

---

## 5. PLAN.md and the session ritual

Project state must be **externalized into an artifact the agent maintains as part of every task's definition of done**. Agent output is bursty and sessions are discontinuous; Jeff's memory doesn't grow because the codebase did. `PLAN.md` is the human's primary interface to the project, and the agent's too, since per-machine agent memory is a cache: **when memory and `PLAN.md` disagree, `PLAN.md` wins.**

Format:

```markdown
## Status
Active:  <project + phase, or "none">
Now:     <T-NNN in progress, or "—">
Next:    <what follows>
Blocked: <blockers incl. cross-repo (AstrOs.Server) waits, or "none">
Last:    <date — last completed outcome>

## <Active project name>
- [x] T-001 ...
- [ ] T-002 ...

## Standalone tasks
- [ ] ...

## Backlog (unscheduled candidates)
- <idea / finding — not yet a task file>

## Log
- YYYY-MM-DD T-NNN: <title>
  - <short sub-bullets, one idea each>
```

- **Verified tasks are the unit of progress,** not lines, commits, or sessions.
- The **Log** is append-only: one dated entry per completed task, plus process and tooling changes. Review rounds on an open PR are not logged individually; that detail survives in PR threads and branch commits. Quick-tier fixes stay out entirely.
- **Backlog** is the inbox for findings and ideas that aren't yet task files (no contract, no verification). Promoting one to a task means writing its file and giving it an ID.

**Session ritual:**

- **Open:** read `PLAN.md` and state status back (active project, in-progress task, next) before touching code. If the summary surprises Jeff, something is wrong *before* any code is written.
- **Close:** update the Status block; append the Log entry for any completed task. A session that ends without this is not finished.

---

## 6. Branching

The model in `CLAUDE.md` (feature branches off `develop`, PR back, `main` reserved for RC cuts, `release/rel_X.Y` for shipped lines) is the same as AstrOs.ESP's; the release machinery is documented there. This workflow adds:

- Branch naming carries the task ID: `feature/T-NNN-<slug>` (`fix/` and `ci/` prefixes keep working for their kinds of work).
- PR titles carry it too: `T-NNN: <title>`, with verification evidence in the body.
- One task per branch. A branch quietly accumulating several tasks is batched review wearing a git costume.
- **Doc-only carve-out:** changes limited to `CLAUDE.md`, `README.md`, `PLAN.md`, `.docs/`, or other prose may be committed directly to `develop`. Anything build-affecting always rides a branch + PR. Never commit to `main`.

Merging remains Jeff's act; the agent never pushes (Jeff pushes via VS Code).

---

## 7. Anti-patterns

- **Estimating anyway.** The only estimate that matters is one-session / not-one-session.
- **Thin cards.** "Fix the connection" as a task with no contract, criteria, or scope fence; the agent fills the gaps with plausible inventions.
- **Batched review.** Letting several tasks land, then reviewing. It recreates the 2,000-line diff the sizing rules exist to prevent.
- **Contract design smuggled into implementation tasks.** The most expensive agent failure is a confidently implemented wrong contract. That's doubly true here: the other side of the HTTP contract is AstrOs.Server, and the other side of an NVS layout is every Screen already in the field.
- **Hand-editing generated UI.** `main/ui/` is regenerated by SquareLine on export; hand edits there are silently lost (as long as SquareLine stays; see `PLAN.md` project B).
- **Status in agent memory.** Memory is per-machine and silently drifts. Status lives in `PLAN.md`; memory holds only non-repo facts.
- **A session that ends without updating `PLAN.md`.** That's how the drift starts.
