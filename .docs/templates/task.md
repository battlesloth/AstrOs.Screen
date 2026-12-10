# T-NNN: <imperative title — what this task accomplishes>

<!-- File: .docs/tasks/T-NNN-<slug>.md. Branch: feature/T-NNN-<slug>. PR title: "T-NNN: <title>".
     Everything above "Implementation checklist" is written and committed BEFORE implementation code.
     Sizing rules and rationale: .docs/agentic-workflow.md §1. -->

## Context

<!-- Why this work exists. Link specs (.docs/specs/), bench observations, the PLAN.md project section. -->

## Contract (pinned — do not change)

<!-- Interfaces this task touches but must not alter: the HTTP sync / script-trigger contract with
     AstrOs.Server (GET /api/remotecontrolsync, GET /api/remotecontrol?id=…, x-token header),
     NVS layouts on Screens already in the field (svc_config_t, wifiProven, API key, host,
     use-gateway),
     the partition table, release artifact names, the LVGL lock rule (every LVGL call holds
     xGuiSemaphore), generated UI in main/ui/ (change it in SquareLine, not by hand).
     If a contract this task needs doesn't exist yet, STOP — designing it is its own task.
     If a pinned contract seems wrong mid-task, stop and raise it; never adapt it silently. -->

## Task

<!-- What to do, stated tightly. One session's worth, zero architectural decisions. -->

## Acceptance criteria

<!-- Agent ticks each box as it is verified, before the PR opens. Human-gated criteria
     (bench sign-off on the real Screen) are ticked at post-merge upkeep. -->

- [ ]
- [ ]

## Out of scope

<!-- The fence. Adjacent improvements observed during work go in a note or the PLAN.md Backlog,
     not the diff. Name the tasks that own the excluded work if they exist. -->

## Verification

<!-- Concrete, runnable proof of completion, written before work starts. Typical shape:
     `./idf.sh build` passes; host unit tests green; bench: <action on the Screen> →
     <observable result on screen or monitor>. -->

## Implementation checklist

<!-- Added when work STARTS, not at authoring time. Check off + commit as work proceeds. -->

- [ ]
