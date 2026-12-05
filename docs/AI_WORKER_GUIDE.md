# AI Worker Operation Guide (Issues & Pull Requests)

This guide explains how to operate the self-hosted GitHub Actions AI Worker workflows in this repository:

- **[AI Issue Solver](../.github/workflows/issue-solver.yml)** — autonomously implements GitHub issues and opens a pull request.
- **[AI PR Assistant](../.github/workflows/pr-assistant.yml)** — updates existing pull requests from `/ai` review comments or manual `workflow_dispatch` runs, and resolves merge conflicts.

---

## 1. Overview & Security

### Access Control & Bot Identity
- **Allowed trigger user:** Only actions triggered by GitHub user **`nickelbert`** (`github.actor == 'nickelbert'`) are allowed to execute either workflow. Comments or labels from other users are ignored.
- **GitHub App authentication:** Both workflows mint a short-lived installation token via `actions/create-github-app-token@v1` (`BOT_APP_ID` / `BOT_PRIVATE_KEY`) and commit under the bot identity `vertomomentum-ai-worker[bot]`.
- **Pull request safeguards:** `AI PR Assistant` refuses to run on closed/merged PRs or cross-repository (fork) PRs.
- **Job timeout:** Each run has a hard `timeout-minutes: 45` limit on the `self-hosted` runner.

### Isolated Docker Sandbox
Both workflows execute the Antigravity CLI (`agy`) inside an ephemeral container (`docker run --rm`) built from **`antigravity-esp32-sandbox:latest`**:
- Mounts the checked-out repository at `/workspace` (and restores host file ownership on exit via `trap "chown -R ... /workspace" EXIT`).
- Reuses a persistent PlatformIO package cache volume (`agent-sandbox_pio-cache:/root/.platformio`) for fast incremental builds.
- Instructs the agent to follow [`.agents/AGENTS.md`](../.agents/AGENTS.md) and [`CODING_STANDARDS.md`](../CODING_STANDARDS.md) and leaves all `git commit` / `git push` operations to the outer workflow.

### Supported Gemini Models

| Model Name | Availability | Notes |
|---|---|---|
| `gemini-4-neon-high` | `AI Issue Solver` (default) & `AI PR Assistant` (default) | Default high-reasoning model for both workflows |
| `gemini-4-neon-medium` | `AI Issue Solver` (`workflow_dispatch`) & `AI PR Assistant` (`/ai --model`, `workflow_dispatch`) | Faster / lighter Neon variant |
| `gemini-4-carbon-high` | `AI Issue Solver` (`workflow_dispatch`) & `AI PR Assistant` (`/ai --model`, `workflow_dispatch`) | High-reasoning Carbon variant |
| `gemini-4-carbon-medium` | `AI Issue Solver` (`workflow_dispatch`) & `AI PR Assistant` (`/ai --model`, `workflow_dispatch`) | Faster / lighter Carbon variant |

### Automatic Verification
Before anything is committed or pushed, both workflows automatically run the full verification suite inside the sandbox container:
1. `pio test -e native -v` — host-based Unity unit tests
2. `pio run -e esp32-c3` — ESP32-C3 firmware build
3. `pio run -e esp32-s3` — ESP32-S3 firmware build

If any test or build fails, the workflow aborts without pushing broken code.

---

## 2. Solving Issues (`AI Issue Solver`)

Workflow file: [`.github/workflows/issue-solver.yml`](../.github/workflows/issue-solver.yml)  
Workflow name in GitHub UI: **`AI Issue Solver (Self-Hosted ESP32 Sandbox)`**

### Option A: Trigger via Label (`ai-solve`)
1. Open the GitHub issue you want the worker to solve.
2. Add the **`ai-solve`** label (as `nickelbert`).
3. The workflow starts immediately using the default model (`gemini-4-neon-high`).

### Option B: Trigger Manually with Model Selection
1. Go to **Actions → AI Issue Solver (Self-Hosted ESP32 Sandbox) → Run workflow**.
2. Fill in the inputs:
   - **`issue_number`** *(required)*: The numeric GitHub issue ID (e.g. `52`).
   - **`model`** *(optional)*: Choose one of `gemini-4-neon-high` *(default)*, `gemini-4-neon-medium`, `gemini-4-carbon-high`, or `gemini-4-carbon-medium`.
3. Click **Run workflow**.

### What Happens Next
1. The bot posts a start comment on the issue indicating the branch (`fix/issue-<N>`) and model.
2. The agent analyzes the codebase, implements the solution, adds or updates unit tests under `test/`, and runs the verification suite.
3. On success, the workflow commits the changes (`fix: resolve issue #<N> (<Title>)`), force-pushes `fix/issue-<N>`, opens a PR against `main` with `Closes #<N>` assigned to `@nickelbert`, and posts the PR link back on the issue.
4. If no file changes are produced, the workflow posts a warning comment on the issue and exits with an error.

### Best Practices for Writing Issues
- **Keep scope focused:** One clear bug fix or feature per issue produces cleaner, easier-to-review PRs.
- **Name relevant files and symbols:** Mention exact file paths, classes, or functions (e.g. `src/WebServer.cpp`, `include/MeterT550.h`) and desired edge-case behavior.
- **Include clear acceptance criteria:** State expected unit tests, log output, or API/config behavior.
- **Avoid parallel runs on overlapping files:** Launching multiple `ai-solve` issues that edit the same files simultaneously can cause merge conflicts once the first PR merges into `main`. (If conflicts happen, use `AI PR Assistant` to resolve them.)

---

## 3. Editing & Syncing Pull Requests (`AI PR Assistant`)

Workflow file: [`.github/workflows/pr-assistant.yml`](../.github/workflows/pr-assistant.yml)  
Workflow name in GitHub UI: **`AI PR Assistant (Self-Hosted ESP32 Sandbox)`**

### Option A: Trigger via PR Comment (`/ai`)
Post a comment on an **open, same-repository** Pull Request (as `nickelbert`) whose body **starts with `/ai`** (no leading spaces before `/ai`; matching is case-insensitive).

You can optionally select a Gemini model directly in the comment using `--model <model>` or `--model=<model>`:
- Allowed models:
  - `gemini-4-neon-high` *(default)*
  - `gemini-4-neon-medium`
  - `gemini-4-carbon-high`
  - `gemini-4-carbon-medium`
- The `--model` flag is parsed and stripped from the instruction before being passed to the agent.
- If `--model` is omitted, the workflow defaults to `gemini-4-neon-high`.
- If `--model` is missing a value or specifies an unsupported model, the workflow posts an error comment listing the allowed models and aborts immediately.

### Option B: Trigger Manually via `workflow_dispatch`
1. Go to **Actions → AI PR Assistant (Self-Hosted ESP32 Sandbox) → Run workflow**.
2. Fill in the inputs:
   - **`pr_number`** *(required)*: The numeric Pull Request ID (e.g. `53`).
   - **`instruction`** *(optional)*: Instructions for the AI PR Assistant. Leave empty to merge the latest base branch and resolve any merge conflicts.
   - **`model`** *(optional)*: Choose one of `gemini-4-neon-high` *(default)*, `gemini-4-neon-medium`, `gemini-4-carbon-high`, or `gemini-4-carbon-medium`.
3. Click **Run workflow**.

### Command Examples

#### 1. Sync with `main` and resolve merge conflicts
```text
/ai
```
When `/ai` is posted with no additional text (or when `instruction` is left empty in `workflow_dispatch`, or only `--model <model>` is supplied), the default instruction is:
> *"Merge latest `<base_ref>` into this branch and resolve any merge conflicts."*

The workflow merges `origin/<base_ref>` (e.g. `origin/main`) into the PR head branch using `git merge --no-edit`, passes any conflicted files to the agent to resolve every conflict marker (`<<<<<<<`, `=======`, `>>>>>>>`), runs the verification suite, and pushes a merge commit to the PR branch.

> [!TIP]
> The workflow performs a **merge** (not a history-rewriting `git rebase`) and uses a standard `git push` (no force-push), keeping PR review history intact.

#### 2. Apply code review feedback, refactor, or add tests
```text
/ai Add a unit test for empty OBIS payloads and simplify the error log message in MeterT550.cpp.
```
```text
/ai Rename local variables to camelCase to comply with CODING_STANDARDS.md and guard against nullptr.
```

#### 3. Select a specific model in a PR comment
Both `--model <model>` and `--model=<model>` forms are supported:
```text
/ai --model gemini-4-neon-medium Add a unit test for empty OBIS payloads.
```
```text
/ai --model=gemini-4-carbon-high Review memory ownership in WebServer.cpp and fix any leaks.
```
```text
/ai --model gemini-4-carbon-medium
```
*(In the last example, because no instruction remains after stripping `--model`, the workflow runs the default merge & conflict-resolution task using `gemini-4-carbon-medium`.)*

#### 4. Sync with `main` AND apply review changes in one run
Automatic merging of `origin/<base_ref>` is triggered whenever **either**:
- GitHub reports the PR as `CONFLICTING`, **or**
- Your instruction (from a `/ai` comment or `workflow_dispatch`) contains any of the keywords (case-insensitive): `rebase`, `merge`, `conflict`, `konflikt`, `update`, `sync`, or `main`.

Example:
```text
/ai Sync with main, resolve any conflicts, and update the README link.
```
```text
/ai --model=gemini-4-neon-high Sync with main, resolve any conflicts, and update the README link.
```

### What Happens Next
1. The bot posts a start comment indicating whether it is merging the base branch, resolving conflicts, or applying review instructions, along with the selected model.
2. After the agent finishes and all verification checks (`pio test -e native -v`, `esp32-c3`, `esp32-s3`) pass, the workflow verifies that no unresolved conflict markers remain, commits and pushes to the PR branch, and posts a summary comment including the model used.
3. If no new commits are needed, the bot reports that no changes were necessary. On failure, it posts a comment reporting the model and linking directly to the workflow run logs.

---

## 4. Quick-Reference Cheat Sheet

| Goal | Workflow | Trigger / Command | Model Behavior |
|---|---|---|---|
| Solve issue with default model | `AI Issue Solver` | Add label **`ai-solve`** to issue | `gemini-4-neon-high` (default) |
| Solve issue with chosen model | `AI Issue Solver` | **Actions → AI Issue Solver → Run workflow** (`issue_number`, `model`) | Selectable (`neon`/`carbon`, `high`/`medium`) |
| Re-run issue solver from scratch | `AI Issue Solver` | Remove & re-add `ai-solve` label, or run manually via **Actions** | Force-pushes `fix/issue-<N>` |
| Sync PR with `main` & resolve conflicts | `AI PR Assistant` | Comment `/ai` on the PR | `gemini-4-neon-high` (default; overridable with `--model`) |
| Apply review feedback / add tests to PR | `AI PR Assistant` | Comment `/ai <instructions>` on the PR | `gemini-4-neon-high` (default; overridable with `--model`) |
| Run PR assistant with chosen model (comment) | `AI PR Assistant` | Comment `/ai --model <model> [instructions]` or `/ai --model=<model> [instructions]` on the PR | Selectable (`neon`/`carbon`, `high`/`medium`) |
| Sync PR with `main` + apply feedback | `AI PR Assistant` | Comment `/ai sync with main and <instructions>` on the PR | `gemini-4-neon-high` (default; overridable with `--model`) |
| Assist PR manually via Actions UI | `AI PR Assistant` | **Actions → AI PR Assistant → Run workflow** (`pr_number`, `instruction`, `model`) | Selectable (`neon`/`carbon`, `high`/`medium`) |

---

## 5. Troubleshooting

### GitHub App JWT `exp` / `iat` Error (Runner Clock Drift)
**Symptom:** The `Generate GitHub App Token` step (`actions/create-github-app-token@v1`) fails with an error about an invalid JWT expiration (`'Expiration time' claim ('exp') must be a numeric value representing the future time` or `Issued at` in the future).  
**Cause:** The self-hosted runner's system clock has drifted from UTC (common on VMs after host suspend/resume).  
**Fix:** Check and re-enable NTP synchronization on the runner host:
```bash
timedatectl status
sudo timedatectl set-ntp true
```
If `systemd-timesyncd` is stalled, restart it (`sudo systemctl restart systemd-timesyncd`) and verify `System clock synchronized: yes`.

### Workflow Stuck in "Queued" (Self-Hosted Runner Offline)
**Symptom:** The workflow triggers normally, but the job stays queued waiting for a `self-hosted` runner.  
**Fix:**
1. Check runner status in GitHub under **Settings → Actions → Runners**.
2. On the runner host, inspect and restart the runner service:
   ```bash
   sudo systemctl status actions.runner.*
   sudo systemctl restart actions.runner.*
   ```

### Error Modifying `.github/workflows/*` Files
**Symptom:** `git push` fails with:
> `refusing to allow a GitHub App to create or update workflow '.github/workflows/...' without 'workflows' permission`

**Cause:** GitHub prevents Apps without the `Workflows: Read & write` permission from pushing changes to workflow YAML files as a security safeguard.  
**Fix:** Edit `.github/workflows/*` files manually in a local checkout and push with your personal credentials (recommended for security), or explicitly grant `Workflows: Read & write` in the GitHub App settings if automated workflow edits are desired.

### Docker Sandbox Image Missing or Permission Denied
**Symptom:** `docker run` fails with `Unable to find image 'antigravity-esp32-sandbox:latest'` or `permission denied while trying to connect to the Docker daemon socket`.  
**Fix:**
- Ensure the `antigravity-esp32-sandbox:latest` image is built/loaded on the self-hosted runner (`docker images`).
- Verify the runner user belongs to the `docker` group (`id`) and the Docker daemon is running (`sudo systemctl status docker`).

### Comment or Label Did Not Trigger a Workflow
- Confirm the action was performed by **`nickelbert`** (other GitHub accounts are intentionally blocked by the `if:` condition).
- For `AI PR Assistant`, verify the PR is **open**, originates from a branch in **this repository** (not a fork), and the comment starts with **`/ai`** at column 0 (no leading spaces or markdown quotes) — or trigger manually via **Actions → AI PR Assistant → Run workflow**.
- For `AI Issue Solver`, if the `ai-solve` label is already attached, remove and re-add it (or trigger via **Actions → Run workflow**).
