# QA: PR validation and formatting

Covers `.github/workflows/pr-validation.yml`, `scripts/check-format.sh` and `.githooks/pre-commit` (T-003). Run it after any change to those, `.clang-format`, or the pinned clang-format version.

## Preconditions

- clang-format 18.1.8: `~/.platformio/penv/bin/clang-format --version`, or `pip install 'clang-format==18.1.8'`.
- The hook active in your clone: `git config core.hooksPath .githooks`.
- For cases 4–6: push access to GitHub and a PR targeting `develop`. A throwaway branch works, closed without merging after case 6, so nothing needs a force push.

## Test cases

### 1. The whole tree is formatted
1. `scripts/check-format.sh 4b825dc642cb6eb9a060e54bf8d69288fbee4904 HEAD`

**Expected:** every listed file is `ok`, exit status 0. (The empty-tree SHA makes every C/C++ file count as changed.)

### 2. The hook formats a staged file
1. Add `int f(int a,int b){return a+b;}` to the end of a `main/` file, stage it, commit.

**Expected:** the commit succeeds, the hook prints `pre-commit: clang-format reformatted 1 file(s):` naming the file, and the committed line reads `int f(int a, int b)` with braces on their own lines. `git status` is clean. Drop the commit afterwards (`git reset --hard HEAD~1`).

### 3. The hook leaves SquareLine output alone
1. Make the same edit in `main/ui/ui.c`, stage it, commit.

**Expected:** no hook message; the line is committed exactly as typed. Drop the commit afterwards.

### 4. PR checks pass
1. Push a branch and open a PR to `develop`. For a throwaway, one empty commit is enough (`git commit --allow-empty`).

**Expected:** `Build (ESP-IDF v5.2.2 container)`, `clang-format (changed files)` and `Build-script unit tests` are green. The build log has `-- App "main" version: 1.0.0-dev.N` (not `-dev.0`: that would mean git failed inside the container). N is one more than the branch tip's `git rev-list --count`, because GitHub builds the PR's merge commit.

### 5. A misformatted file fails `format`
1. On the PR branch, commit a misformatted line in a `main/` file with `git commit --no-verify` (with the hook active, a plain commit would fix the line), and push.

**Expected:** `clang-format (changed files)` goes red and its log names the file with `FAIL`. Drop the commit and force-push; it goes green.

### 6. A compile error fails `build`
1. Commit a line that doesn't compile (e.g. `int x = ;`) in a `main/` file and push. One line covers cases 5 and 6 at once: `int  x =;` (a double space, and no initializer).

**Expected:** `Build` goes red with the compiler error (`expected primary-expression before ';' token` for the line above), and `Build-script unit tests` stays green. Drop the commit and force-push, or close a throwaway PR without merging and delete its branch.

## Edge cases / negative tests

### 7. Partly staged file
1. Make two separate misformatted edits to one `main/` file. Stage only the first (`git add -p`, or VS Code's "Stage Selected Ranges"). Commit.

**Expected:** the hook prints `pre-commit: not formatted (unstaged changes too; …)` naming the file. The commit contains only the first edit, unformatted, and the second edit is still unstaged in the working tree.

### 8. No clang-format installed
1. `PATH=/usr/bin:/bin CLANG_FORMAT= HOME=/nonexistent git commit …` with a staged C/C++ file.

**Expected:** the hook prints `pre-commit: clang-format not found. Skipping format check.` and the commit goes through. `scripts/check-format.sh` in the same environment exits 2 with an install hint.

### 9. Only non-C/C++ or excluded files changed
1. `scripts/check-format.sh HEAD~1 HEAD` on a commit that only touches `.md` files or `main/ui/`.

**Expected:** `No C/C++ files to check.`, exit status 0.

### 10. Bad ref
1. `scripts/check-format.sh no-such-ref HEAD`

**Expected:** `check-format: not a commit or tree: no-such-ref` on stderr, exit status 2.
