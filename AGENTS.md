# Repository instructions for Coding Agent (CODEX, Antigravity etc.)

Before making changes, read `Current Project Status and Plan.md` in full. It contains the project mission, current state, hardware context, user authorization boundaries, test plan and required next actions.

Also read FORK_IMPROVEMENTS.md, docs/THREE_DEVICE_LAB_PROTOCOL.md and .github/workflows/pr-build-check.yml before planning work.

## Operating rules
- Work on feature/sensecap-repeater-room only. Keep PR #1 open and draft.
- Routine code changes, tests, local builds, benchmarks, documentation and CI reruns are authorized.
- Never flash hardware, perform RF tests, merge the PR or mark it ready without explicit user approval.
- Never run physical power-interruption tests. Do not add Canadian RF-compliance gates.
- Preserve the integrated architecture: upstream Repeater application with Room Server as an internal service.
- Preserve existing persistent data and identity. Never silently format programmed storage or replace an invalid existing identity.
- Keep changes small and evidence-driven. Do not reintroduce the rejected two-slot NodePrefs complexity.
- After changes, run relevant focused tests, full native tests and applicable firmware builds. Inspect CI logs and exact-head artifacts; do not report success without evidence.
- Distinguish host benchmark/static compiler estimates from real-device runtime measurements.
- Stop at the physical-test gate and give the user exact artifacts, hashes, instructions and remaining physical steps. Do not initiate those steps.
